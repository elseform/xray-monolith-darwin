// Standalone display probe, deliberately independent of the game and DXMT.
// Green/red clears stand in for generated/real images; no interpolation runs.
#import <Cocoa/Cocoa.h>
#import <CoreGraphics/CoreGraphics.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <deque>
#include <memory>
#include <mutex>
#include <vector>

namespace {
struct Pair {
    unsigned id;
    double submitted, half, realDue;
    bool generatedSent = false;
};
struct Observation {
    unsigned id;
    bool generated;
    double submitted, target, presented;
};
struct State {
    std::mutex mutex;
    std::deque<Pair> pairs;
    std::vector<Observation> observations;
    std::vector<double> leads;
    id<MTLCommandQueue> gpu;
    double refresh = 0, lead = 0;
    unsigned warmup = 0, pending = 0, peak = 0, capacity = 0, gpuErrors = 0;
    bool interpolated = false;
};
struct Result {
    double p95 = 0, drift = 0;
    bool passed = false;
};
double percentile(std::vector<double> values, double fraction) {
    if (values.empty()) return 0;
    std::sort(values.begin(), values.end());
    return values[std::min(values.size() - 1, size_t(std::ceil(values.size() * fraction)) - 1)];
}
void pump() {
    while (NSEvent* event = [NSApp nextEventMatchingMask:NSEventMaskAny
        untilDate:[NSDate distantPast] inMode:NSDefaultRunLoopMode dequeue:YES])
        [NSApp sendEvent:event];
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.001]];
}
}

@interface D90DisplayDelegate : NSObject<CAMetalDisplayLinkDelegate>
@property(nonatomic) std::shared_ptr<State> state;
@end
@implementation D90DisplayDelegate
- (void)metalDisplayLink:(CAMetalDisplayLink*)link needsUpdate:(CAMetalDisplayLinkUpdate*)update {
    (void)link;
    auto state = self.state;
    Pair pair{};
    bool generated = false, warmup = false;
    const double target = update.targetPresentationTimestamp;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (state->warmup < 16) {
            warmup = true;
            if (state->warmup >= 8)
                state->leads.push_back(target - CACurrentMediaTime());
            ++state->warmup;
            if (state->warmup == 16) state->lead = percentile(state->leads, .5);
        } else {
            if (state->pairs.empty()) return;
            auto& front = state->pairs.front();
            generated = state->interpolated && !front.generatedSent;
            const double due = front.realDue - (generated ? front.half : 0);
            // Round absolute source-anchored deadlines independently. Adding a
            // rounded half interval to each prior present accumulates phase error.
            if (target + state->refresh * .5 < due) return;
            pair = front;
            if (generated) front.generatedSent = true;
            else state->pairs.pop_front();
        }
    }
    id<CAMetalDrawable> drawable = update.drawable;
    id<MTLCommandBuffer> buffer = [state->gpu commandBuffer];
    auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = drawable.texture;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = warmup ? MTLClearColorMake(.1,.1,.1,1)
        : MTLClearColorMake(generated ? 0 : .6, generated ? .6 : 0, 0, 1);
    [[buffer renderCommandEncoderWithDescriptor:pass] endEncoding];
    if (!warmup) {
        [drawable addPresentedHandler:^(id<MTLDrawable> shown) {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->observations.push_back({pair.id, generated, pair.submitted, target, shown.presentedTime});
            if (!generated) --state->pending;
        }];
    }
    [buffer addCompletedHandler:^(id<MTLCommandBuffer> completed) {
        if (completed.status == MTLCommandBufferStatusError) {
            std::lock_guard<std::mutex> lock(state->mutex);
            ++state->gpuErrors;
        }
    }];
    [buffer presentDrawable:drawable];
    [buffer commit];
}
@end

namespace {
Result runCase(CAMetalLayer* layer, NSWindow* window, FILE* samples,
               const char* pattern, bool interpolated, unsigned rate) {
    auto state = std::make_shared<State>();
    state->gpu = [layer.device newCommandQueue];
    state->refresh = 1.0 / rate;
    state->interpolated = interpolated;
    auto delegate = [D90DisplayDelegate new];
    delegate.state = state;
    auto link = [[CAMetalDisplayLink alloc] initWithMetalLayer:layer];
    link.delegate = delegate;
    link.preferredFrameLatency = 1;
    link.preferredFrameRateRange = CAFrameRateRangeMake(1, rate, rate);
    [link addToRunLoop:NSRunLoop.currentRunLoop forMode:NSDefaultRunLoopMode];
    const double warmDeadline = CACurrentMediaTime() + 5;
    while (state->warmup < 16 && CACurrentMediaTime() < warmDeadline) pump();
    if (state->warmup < 16) {
        [link invalidate];
        std::printf("FAIL pattern=%s mode=%s reason=display-link-warmup-timeout\n",
                    pattern, interpolated ? "2x" : "ordinary");
        return {};
    }
    unsigned submitted = 0;
    double next = CACurrentMediaTime(), previous = next - 1.0 / 30;
    const double sourceEnd = next + 2;
    const bool variable = pattern[0] == 'v';
    const double base = pattern[0] == '2' ? 1.0 / 24 : 1.0 / 30;
    constexpr std::array<double, 4> intervals{1.0/30, 1.0/24, 1.0/27, 1.0/20};
    bool active = true, wasInactive = false;
    while (CACurrentMediaTime() < sourceEnd + 3) {
        const double now = CACurrentMediaTime();
        if (!window.visible || window.miniaturized || !NSApp.active) wasInactive = true;
        if (active && now >= next) {
            if (now >= sourceEnd) active = false;
            else {
                const double half = (now - previous) * .5;
                std::lock_guard<std::mutex> lock(state->mutex);
                if (state->pending == 3) ++state->capacity;
                else {
                    ++state->pending;
                    state->peak = std::max(state->peak, state->pending);
                    // Baseline and 2x share calibrated callback lead. The extra
                    // half source interval is explicit and measured separately.
                    const double due = now + state->lead + (interpolated ? half : 0);
                    state->pairs.push_back({submitted, now, half, due});
                }
                previous = now;
                ++submitted;
                next += variable ? intervals[(submitted - 1) % intervals.size()] : base;
            }
        }
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            if (!active && !state->pending) break;
        }
        pump();
    }
    [link invalidate];
    // Callbacks hold shared ownership; a late presentation cannot access a
    // destroyed case. Copy observations only while holding their shared mutex.
    std::vector<Observation> observations;
    unsigned pending, peak, capacity, errors;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        observations = state->observations;
        pending = state->pending; peak = state->peak;
        capacity = state->capacity; errors = state->gpuErrors;
    }
    std::sort(observations.begin(), observations.end(), [](auto a, auto b) {
        return a.presented < b.presented;
    });
    bool ordered = true;
    unsigned real = 0, generated = 0;
    double last = 0;
    std::vector<double> latencies, first, tail, gaps;
    for (const auto& o : observations) {
        std::fprintf(samples, "%s,%s,%u,%s,%.9f,%.9f,%.9f,%.3f\n", pattern,
            interpolated ? "2x" : "ordinary", o.id, o.generated ? "generated" : "real",
            o.submitted, o.target, o.presented, (o.presented-o.submitted)*1000);
        ordered &= o.presented > last && std::isfinite(o.presented);
        if (last > 0) gaps.push_back((o.presented-last)*1000);
        if (o.generated) {
            ordered &= interpolated && o.id == real && generated == real;
            ++generated;
        } else {
            ordered &= o.id == real && (!interpolated || generated == real+1);
            ++real;
            const double latency = (o.presented-o.submitted)*1000;
            latencies.push_back(latency);
            if (o.id < submitted/3) first.push_back(latency);
            if (o.id >= submitted*2/3) tail.push_back(latency);
        }
        last = o.presented;
    }
    const double p95 = percentile(latencies, .95);
    const double drift = percentile(tail, .5) - percentile(first, .5);
    const bool passed = ordered && !pending && !capacity && !errors && !wasInactive &&
        peak <= 3 && real == submitted && generated == (interpolated ? submitted : 0) &&
        std::abs(drift) < state->refresh*2000;
    std::printf("%s pattern=%s mode=%s submitted=%u real=%u generated=%u peak_pairs=%u "
        "capacity=%u pending=%u gpu_errors=%u inactive=%u lead_ms=%.3f "
        "real_p50_ms=%.3f real_p95_ms=%.3f drift_ms=%.3f gap_p50_ms=%.3f gap_p95_ms=%.3f\n",
        passed ? "PASS" : "FAIL", pattern, interpolated ? "2x" : "ordinary", submitted,
        real, generated, peak, capacity, pending, errors, wasInactive, state->lead*1000,
        percentile(latencies,.5), p95, drift, percentile(gaps,.5), percentile(gaps,.95));
    std::fflush(stdout);
    return {p95, drift, passed};
}
}

int main(int argc, char** argv) { @autoreleasepool {
    if (argc != 2) { std::fprintf(stderr,"Usage: %s samples.csv\n",argv[0]); return 2; }
    FILE* samples = std::fopen(argv[1], "w");
    if (!samples) { std::perror("samples.csv"); return 2; }
    std::fprintf(samples,"pattern,mode,source_id,kind,submitted,target,presented,latency_ms\n");
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    auto device = MTLCreateSystemDefaultDevice();
    if (!device) { std::fclose(samples); std::fprintf(stderr,"No Metal device\n"); return 2; }
    auto layer = [CAMetalLayer layer];
    layer.device = device; layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.drawableSize = CGSizeMake(512,288); layer.maximumDrawableCount = 3;
    layer.displaySyncEnabled = YES;
    auto window = [[NSWindow alloc] initWithContentRect:NSMakeRect(100,100,512,288)
        styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    window.title = @"native test presenter probe — keep this window visible";
    window.contentView.wantsLayer = YES; window.contentView.layer = layer;
    [window center]; [window makeKeyAndOrderFront:nil]; [NSApp activateIgnoringOtherApps:YES];
    unsigned rate = unsigned(window.screen.maximumFramesPerSecond);
    if (!rate) { std::fclose(samples); std::fprintf(stderr,"Unknown screen refresh limit\n"); return 2; }
    const auto displayID = [window.screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
    CGDisplayModeRef mode = CGDisplayCopyDisplayMode(displayID);
    std::printf("device=%s screen=%s display_id=%u maximum_hz=%u mode_hz=%.3f "
        "macos=%s display_sync=1 drawable_count=3\n", device.name.UTF8String,
        window.screen.localizedName.UTF8String, displayID, rate,
        mode ? CGDisplayModeGetRefreshRate(mode) : 0,
        NSProcessInfo.processInfo.operatingSystemVersionString.UTF8String);
    if (mode) CGDisplayModeRelease(mode);
    std::puts("Synthetic clears only: this measures a presenter candidate, not DXMT, "
        "interpolation cost, physical scanout or input-to-photon latency.");
    bool passed = true;
    for (const char* pattern : {"30", "24", "variable"}) {
        auto ordinary = runCase(layer, window, samples, pattern, false, rate);
        auto doubled = runCase(layer, window, samples, pattern, true, rate);
        const double extra = doubled.p95-ordinary.p95;
        const double bound = 25+2*1000.0/rate;
        const bool pairPassed = ordinary.passed && doubled.passed && extra <= bound;
        std::printf("%s comparison=%s extra_real_p95_ms=%.3f bound_ms=%.3f\n",
                    pairPassed ? "PASS" : "FAIL", pattern, extra, bound);
        passed &= pairPassed;
    }
    std::fclose(samples); [window orderOut:nil];
    std::puts(passed ? "RESULT PASS" : "RESULT FAIL — retain logs for analysis");
    return passed ? 0 : 1;
}}

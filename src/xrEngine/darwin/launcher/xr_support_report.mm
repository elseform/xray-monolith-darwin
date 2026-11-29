#include "xr_support_report.h"
#include "xr_launcher_services.h"
#include "../../../xrCore/darwin/mo2_import.h"
#include <libproc.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <unistd.h>
#include <cmath>
#include <cstdio>

namespace {
NSString* active_session;
NSFileManager* files() { return NSFileManager.defaultManager; }
NSString* fail(NSString** error, NSString* text) { if (error) *error = text; return nil; }
bool regular(NSString* path) {
    if (![path isKindOfClass:NSString.class] || !path.length) return false;
    return [[[files() attributesOfItemAtPath:path error:nil] objectForKey:NSFileType] isEqual:NSFileTypeRegular];
}
NSData* bounded(NSString* path, unsigned long long limit = 32 * 1024 * 1024) {
    if (!regular(path) || [[files() attributesOfItemAtPath:path error:nil][NSFileSize] unsignedLongLongValue] > limit) return nil;
    return [NSData dataWithContentsOfFile:path options:0 error:nil];
}
NSDictionary* json_file(NSString* path) {
    NSData* data = bounded(path);
    id value = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
    return [value isKindOfClass:NSDictionary.class] ? value : nil;
}
bool write_json(id object, NSString* path) {
    NSData* data = [NSJSONSerialization dataWithJSONObject:object options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys error:nil];
    return data && [data writeToFile:path options:NSDataWritingAtomic error:nil];
}
NSDate* crash_date(NSString* text) {
    if (![text isKindOfClass:NSString.class]) return nil;
    NSISO8601DateFormatter* iso = [NSISO8601DateFormatter new];
    iso.formatOptions = NSISO8601DateFormatWithInternetDateTime | NSISO8601DateFormatWithFractionalSeconds;
    NSDate* date = [iso dateFromString:text];
    if (date) return date;
    iso.formatOptions = NSISO8601DateFormatWithInternetDateTime;
    date = [iso dateFromString:text];
    if (date) return date;
    NSDateFormatter* formatter = [NSDateFormatter new];
    formatter.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    for (NSString* format in @[@"yyyy-MM-dd HH:mm:ss.SSS Z", @"yyyy-MM-dd HH:mm:ss Z"]) {
        formatter.dateFormat = format;
        date = [formatter dateFromString:text]; if (date) return date;
    }
    return nil;
}
NSString* canonical(NSString* path) {
    return [path isKindOfClass:NSString.class] ? path.stringByStandardizingPath.stringByResolvingSymlinksInPath : @"";
}
NSDictionary* read_ips(NSString* path) {
    NSData* bytes = bounded(path);
    if (!bytes) return nil;
    NSString* text = [[NSString alloc] initWithData:bytes encoding:NSUTF8StringEncoding];
    NSRange newline = [text rangeOfString:@"\n"];
    if (!text || newline.location == NSNotFound) return nil;
    NSData* body = [[text substringFromIndex:newline.location + 1] dataUsingEncoding:NSUTF8StringEncoding];
    id value = [NSJSONSerialization JSONObjectWithData:body options:0 error:nil];
    return [value isKindOfClass:NSDictionary.class] ? value : nil;
}
NSString* binary_uuid() {
    const mach_header_64* header = reinterpret_cast<const mach_header_64*>(_dyld_get_image_header(0));
    if (!header || header->magic != MH_MAGIC_64) return @"";
    const load_command* command = reinterpret_cast<const load_command*>(header + 1);
    for (uint32_t i = 0; i < header->ncmds; ++i) {
        if (command->cmd == LC_UUID) {
            const uuid_command* uuid = reinterpret_cast<const uuid_command*>(command);
            return [[[NSUUID alloc] initWithUUIDBytes:uuid->uuid] UUIDString];
        }
        command = reinterpret_cast<const load_command*>(reinterpret_cast<const char*>(command) + command->cmdsize);
    }
    return @"";
}
NSString* mod_version(NSString* directory) {
    NSData* data = bounded([directory stringByAppendingPathComponent:@"meta.ini"], 1024 * 1024);
    NSString* text = data ? [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] : nil;
    bool general = false;
    for (NSString* raw in [text componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet]) {
        NSString* line = [raw stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        if ([line hasPrefix:@"["]) { general = [line caseInsensitiveCompare:@"[General]"] == NSOrderedSame; continue; }
        NSRange eq = [line rangeOfString:@"="];
        if (general && eq.location != NSNotFound &&
            [[[line substringToIndex:eq.location] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet] caseInsensitiveCompare:@"version"] == NSOrderedSame)
            return [[line substringFromIndex:eq.location + 1] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
    }
    return @"Unavailable";
}
bool copy(NSString* source, NSString* destination) {
    return regular(source) && [files() copyItemAtPath:source toPath:destination error:nil];
}
}

namespace xr_support {
NSDictionary* capture_evidence()
{
    NSDictionary* resolved = RuntimeConfiguration::snapshot();
    NSMutableDictionary* settings = [NSMutableDictionary new];
    for (NSString* key in resolved) {
        bool runtime = [resolved[key][@"managed"] boolValue];
        for (NSString* prefix in @[@"DARWIN_", @"ANOMALY_", @"DXMT_", @"MTL_", @"ALSOFT_", @"VKD3D_", @"DYLD_"])
            runtime = runtime || [key hasPrefix:prefix];
        if (runtime) settings[key] = resolved[key];
    }
    NSMutableArray* mods = [NSMutableArray new];
    NSString* instance = settings[@"DARWIN_MO2_INSTANCE"][@"value"];
    NSString* profile = settings[@"DARWIN_MO2_PROFILE"][@"value"];
    NSString* modError = @"";
    if (instance.length) {
        xr_mod::MO2Installation installation; xr_mod::ModList list; std::string error;
        if (xr_mod::read_mo2_installation(instance.UTF8String, installation, error) &&
            xr_mod::read_mo2_modlist(installation, profile.length ? std::string(profile.UTF8String) : installation.selected_profile, list, error, false)) {
            if (!profile.length) profile = @(installation.selected_profile.c_str());
            for (const auto& entry : list.entries) {
                NSString* directory = @(entry.directory.c_str());
                [mods addObject:@{@"name":@(entry.name.c_str()), @"enabled":@(entry.enabled), @"available":@(entry.available),
                    @"priority":@(entry.priority), @"version":mod_version(directory)}];
            }
        } else modError = @(error.c_str());
    }
    NSData* manifest = bounded(InstallationService::build_manifest_path());
    return @{@"settings":settings, @"modlist":@{@"instance":instance ?: @"", @"profile":profile ?: @"", @"mods":mods, @"error":modError},
        @"manifest":manifest ?: [@"{\"available\":false}\n" dataUsingEncoding:NSUTF8StringEncoding]};
}

NSString* write_session(NSString* root, NSDictionary* identity, NSDictionary* evidence, NSString** error)
{
    NSString* session = [root stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    if (![files() createDirectoryAtPath:session withIntermediateDirectories:YES attributes:@{NSFilePosixPermissions:@0700} error:nil])
        return fail(error, @"Cannot create the session evidence folder. Check log-folder permissions.");
    bool ok = write_json(identity, [session stringByAppendingPathComponent:@"session.json"]) &&
        write_json(evidence[@"settings"], [session stringByAppendingPathComponent:@"effective-settings.json"]) &&
        write_json(evidence[@"modlist"], [session stringByAppendingPathComponent:@"modlist.json"]) &&
        [evidence[@"manifest"] writeToFile:[session stringByAppendingPathComponent:@"BUILD-MANIFEST.json"] options:NSDataWritingAtomic error:nil];
    if (!ok) { [files() removeItemAtPath:session error:nil]; return fail(error, @"Cannot save the session evidence. Check log-folder permissions."); }
    return session;
}

bool attach_log(NSString* session, NSString* log, NSString** error)
{
    NSMutableDictionary* identity = [json_file([session stringByAppendingPathComponent:@"session.json"]) mutableCopy];
    if (!identity || !regular(log)) { fail(error, @"The session log is unavailable."); return false; }
    identity[@"log"] = canonical(log);
    return write_json(identity, [session stringByAppendingPathComponent:@"session.json"]);
}

void begin_session()
{
    @autoreleasepool {
        proc_bsdinfo info = {};
        const bool identityKnown = proc_pidinfo(getpid(), PROC_PIDTBSDINFO, 0, &info, sizeof(info)) == sizeof(info);
        NSDictionary* identity = @{@"pid":@(getpid()), @"started":@(identityKnown ? info.pbi_start_tvsec + info.pbi_start_tvusec / 1e6 : NSDate.date.timeIntervalSince1970),
            @"executable":canonical(NSBundle.mainBundle.executablePath), @"uuid":binary_uuid(), @"processIdentityKnown":@(identityKnown)};
        NSString* error = nil;
        active_session = write_session(InstallationService::runner_appdata_path(@"logs/support-sessions"), identity, capture_evidence(), &error);
        if (!active_session) fprintf(stderr, "Support report: %s\n", error.UTF8String);
        session_log_opened = [](const char* path) { @autoreleasepool {
            if (active_session) { NSString* error = nil; if (!attach_log(active_session, @(path), &error)) fprintf(stderr, "Support report: could not attach session log\n"); }
        }};
    }
}
void end_session()
{
    session_log_opened = nullptr;
    if (!active_session) return;
    NSMutableDictionary* identity = [json_file([active_session stringByAppendingPathComponent:@"session.json"]) mutableCopy];
    if (identity) { identity[@"ended"] = @(NSDate.date.timeIntervalSince1970); write_json(identity, [active_session stringByAppendingPathComponent:@"session.json"]); }
}

bool matches_crash(NSDictionary* session, NSDictionary* crash)
{
    if (![session[@"processIdentityKnown"] isKindOfClass:NSNumber.class] || ![session[@"pid"] isKindOfClass:NSNumber.class] ||
        ![session[@"started"] isKindOfClass:NSNumber.class] || (session[@"ended"] && ![session[@"ended"] isKindOfClass:NSNumber.class])) return false;
    if (![session[@"processIdentityKnown"] boolValue] || ![session[@"pid"] isEqual:crash[@"pid"]] ||
        ![canonical(session[@"executable"]) isEqual:canonical(crash[@"procPath"])]) return false;
    NSDate* launch = crash_date(crash[@"procLaunch"]);
    NSDate* captured = crash_date(crash[@"captureTime"]);
    const double started = [session[@"started"] doubleValue];
    if (!launch || !captured || fabs(launch.timeIntervalSince1970 - started) > 1 || captured.timeIntervalSince1970 < started ||
        (session[@"ended"] && captured.timeIntervalSince1970 > [session[@"ended"] doubleValue] + 1)) return false;
    NSString* uuid = session[@"uuid"];
    if (![uuid isKindOfClass:NSString.class] || !uuid.length || ![crash[@"usedImages"] isKindOfClass:NSArray.class]) return false;
    for (id image in crash[@"usedImages"])
        if ([image isKindOfClass:NSDictionary.class] && [image[@"uuid"] isKindOfClass:NSString.class] &&
            [uuid caseInsensitiveCompare:image[@"uuid"]] == NSOrderedSame &&
            [canonical(image[@"path"]) isEqual:canonical(session[@"executable"])]) return true;
    return false;
}

NSString* collect(NSString* sessions, NSString* diagnostics, NSString* output, NSString** error, NSDictionary* currentEvidence)
{
    NSString* logFolder = sessions.stringByDeletingLastPathComponent;
    NSString* selected = nil; NSDictionary* identity = nil; NSString* log = nil;
    NSDate* newestLog = NSDate.distantPast;
    for (NSString* name in [files() contentsOfDirectoryAtPath:logFolder error:nil]) {
        if (![name hasPrefix:@"darwin-"] || ![name.pathExtension isEqual:@"log"]) continue;
        NSString* path = [logFolder stringByAppendingPathComponent:name];
        NSDictionary* attributes = [files() attributesOfItemAtPath:path error:nil];
        NSDate* date = attributes[NSFileCreationDate] ?: attributes[NSFileModificationDate];
        if (regular(path) && date && [date compare:newestLog] == NSOrderedDescending) { newestLog = date; log = path; }
    }
    if (log) for (NSString* name in [files() contentsOfDirectoryAtPath:sessions error:nil]) {
        NSString* candidate = [sessions stringByAppendingPathComponent:name];
        NSDictionary* value = json_file([candidate stringByAppendingPathComponent:@"session.json"]);
        if ([canonical(value[@"log"]) isEqual:canonical(log)]) { selected = candidate; identity = value; break; }
    }
    // Older builds have logs but no snapshots. Label current context separately
    // and never guess a crash-report association from modification times.
    bool legacy = !log || ![canonical(log) isEqual:canonical(identity[@"log"])];
    NSString* token = NSUUID.UUID.UUIDString;
    NSString* staging = [NSTemporaryDirectory() stringByAppendingPathComponent:[@"Anomaly-report-" stringByAppendingString:token]];
    if (![files() createDirectoryAtPath:staging withIntermediateDirectories:NO attributes:@{NSFilePosixPermissions:@0700} error:nil])
        return fail(error, @"Cannot create the temporary report folder.");
    bool ok = !log || copy(log, [staging stringByAppendingPathComponent:@"session.log"]);
    if (!legacy) {
        for (NSString* name in @[@"session.json", @"effective-settings.json", @"modlist.json", @"BUILD-MANIFEST.json"])
            ok = copy([selected stringByAppendingPathComponent:name], [staging stringByAppendingPathComponent:name]) && ok;
    } else {
        NSDictionary* evidence = currentEvidence ?: capture_evidence();
        ok = write_json(@{@"log":log ?: NSNull.null, @"logAvailable":@(log != nil), @"historicalEvidenceAvailable":@NO}, [staging stringByAppendingPathComponent:@"session.json"]) && ok;
        ok = write_json(evidence[@"settings"], [staging stringByAppendingPathComponent:@"current-effective-settings.json"]) && ok;
        ok = write_json(evidence[@"modlist"], [staging stringByAppendingPathComponent:@"current-modlist.json"]) && ok;
        ok = [evidence[@"manifest"] writeToFile:[staging stringByAppendingPathComponent:@"current-BUILD-MANIFEST.json"] options:NSDataWritingAtomic error:nil] && ok;
    }
    NSString* matching = nil; NSDate* latest = NSDate.distantPast;
    if (!legacy) for (NSString* name in [files() contentsOfDirectoryAtPath:diagnostics error:nil]) {
        if (![name.pathExtension isEqual:@"ips"]) continue;
        NSString* path = [diagnostics stringByAppendingPathComponent:name];
        NSDictionary* crash = read_ips(path);
        if (matches_crash(identity, crash)) {
            NSDate* date = crash_date(crash[@"captureTime"]);
            if ([date compare:latest] == NSOrderedDescending) { latest = date; matching = path; }
        }
    }
    if (matching) ok = copy(matching, [staging stringByAppendingPathComponent:@"macOS-crash.ips"]) && ok;
    NSString* notes = !log ? @"No native game session log is available. Files prefixed current- describe the installation and settings at collection time. No historical context or crash association is claimed. No game launch is needed to create this report.\n" : legacy ? @"This log predates per-session evidence. Historical settings, mods, build identity and exact crash matching are unavailable. Files prefixed current- describe collection time, not the old run. No crash report was guessed.\n" :
        (matching ? @"Run evidence was captured before engine initialization. The macOS crash report matches PID, process start, executable path and binary UUID.\n" : @"Run evidence was captured before engine initialization. No matching macOS crash report was available. Reports can arrive later; collect again if needed.\n");
    ok = [notes writeToFile:[staging stringByAppendingPathComponent:@"README.txt"] atomically:YES encoding:NSUTF8StringEncoding error:nil] && ok;
    NSString* archive = [output stringByAppendingPathComponent:[@"Anomaly-report-" stringByAppendingString:[token stringByAppendingPathExtension:@"zip"]]];
    if (ok) ok = [files() createDirectoryAtPath:output withIntermediateDirectories:YES attributes:@{NSFilePosixPermissions:@0700} error:nil];
    if (ok) {
        NSTask* zip = [NSTask new]; zip.executableURL = [NSURL fileURLWithPath:@"/usr/bin/ditto"];
        zip.arguments = @[@"-c", @"-k", @"--norsrc", staging, [staging stringByAppendingString:@".zip"]];
        zip.standardOutput = NSFileHandle.fileHandleWithNullDevice; zip.standardError = NSFileHandle.fileHandleWithNullDevice;
        ok = [zip launchAndReturnError:nil]; if (ok) { [zip waitUntilExit]; ok = zip.terminationStatus == 0; }
    }
    if (ok) ok = [files() moveItemAtPath:[staging stringByAppendingString:@".zip"] toPath:archive error:nil];
    [files() removeItemAtPath:[staging stringByAppendingString:@".zip"] error:nil];
    [files() removeItemAtPath:staging error:nil];
    if (!ok) { [files() removeItemAtPath:archive error:nil]; return fail(error, @"Some report evidence could not be read or the ZIP could not be written. Check file and destination permissions."); }
    return archive;
}
} // namespace xr_support

#import "xr_mod_installer.h"
#include <algorithm>
#include <set>
#include <stdexcept>
#include "xr_fomod_model.h"
@interface XRModOptionTarget : NSObject
@property(copy) void (^changed)(NSButton *sender);
- (void)change:(id)sender;
@end
@implementation XRModOptionTarget
- (void)change:(id)sender {
  if (self.changed)
    self.changed(sender);
}
@end
// Option buttons report hover so the preview pane follows the pointer.
@interface XRModOptionButton : NSButton
@property(copy) void (^hovered)(void);
@property(strong) NSTrackingArea *hoverArea;
@end
@implementation XRModOptionButton
- (void)updateTrackingAreas {
  if (self.hoverArea)
    [self removeTrackingArea:self.hoverArea];
  self.hoverArea = [[NSTrackingArea alloc]
      initWithRect:NSZeroRect
           options:NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways |
                   NSTrackingInVisibleRect
             owner:self
          userInfo:nil];
  [self addTrackingArea:self.hoverArea];
  [super updateTrackingAreas];
}
- (void)mouseEntered:(NSEvent *)event {
  if (self.hovered)
    self.hovered();
}
@end
// Scroll documents use a top-left origin even when the choices fit one page.
@interface XRModInstallerDocument : NSView
@end
@implementation XRModInstallerDocument
- (BOOL)isFlipped { return YES; }
@end
namespace {
namespace fs = std::filesystem;
using namespace xr_fomod;
NSSize choice_viewport() {
  // Leave room for the alert heading/buttons and the screen's menu bar and Dock.
  NSRect screen = (NSApp.keyWindow.screen ?: NSScreen.mainScreen).visibleFrame;
  return NSMakeSize(MIN(1120, MAX(280, NSWidth(screen) - 180)),
                    MIN(640, MAX(160, NSHeight(screen) - 260)));
}
NSScrollView* choice_scroll(NSStackView* stack, NSSize viewport) {
  const CGFloat width = viewport.width - 24;
  [stack.widthAnchor constraintEqualToConstant:width].active = YES;
  for (NSView* view in stack.arrangedSubviews) {
    [view.widthAnchor constraintEqualToConstant:width].active = YES;
    if ([view isKindOfClass:NSTextField.class])
      ((NSTextField*)view).preferredMaxLayoutWidth = width;
  }
  CGFloat height = ceil(stack.fittingSize.height);
  stack.frame = NSMakeRect(0, 0, width, height);
  NSView* document = [[XRModInstallerDocument alloc]
      initWithFrame:NSMakeRect(0, 0, viewport.width, height)];
  [document addSubview:stack];
  [document layoutSubtreeIfNeeded];
  NSScrollView* scroll = [[NSScrollView alloc]
      initWithFrame:NSMakeRect(0, 0, viewport.width, MIN(viewport.height, MAX(300, height)))];
  scroll.hasVerticalScroller = YES;
  scroll.autohidesScrollers = YES;
  scroll.documentView = document;
  return scroll;
}
Mapping choose_fomod(FomodModel& model, const xr_mod::Layout& layout,
                     const std::function<NSInteger(NSAlert*)>& present)
{
    model.load(layout);
    auto steps = ordered(child(model.document.rootElement, @"installSteps"), @"installStep");
    NSMutableDictionary<NSNumber *, NSArray<NSXMLElement *> *> *selections =
        [NSMutableDictionary new];
    NSInteger index = 0;
    std::vector<NSInteger> visited;
    while (index < (NSInteger)steps.count) {
      [model.flags removeAllObjects];
      for (NSInteger prior = 0; prior < index; ++prior)
        for (NSXMLElement *plugin in selections[@(prior)])
          for (NSXMLElement *f in children(child(plugin, @"conditionFlags"),
                                           @"flag"))
            model.flags[attr(f, @"name")] = f.stringValue ?: @"";
      NSXMLElement *step = steps[index];
      if (!model.dependency(child(step, @"visible"))) {
        [selections removeObjectForKey:@(index)];
        ++index;
        continue;
      }
      NSStackView *stack = [NSStackView stackViewWithViews:@[]];
      NSSize viewport = choice_viewport();
      stack.orientation = NSUserInterfaceLayoutOrientationVertical;
      stack.alignment = NSLayoutAttributeLeading;
      stack.spacing = 14;
      // Two panes: a compact option list and a preview of the hovered or
      // clicked option, so images and long descriptions do not stretch the list.
      const CGFloat listWidth = MIN(400, MAX(240, floor(viewport.width * 0.4)));
      const CGFloat previewX = listWidth + 17;
      const CGFloat previewWidth = MAX(0, viewport.width - previewX);
      const CGFloat height = viewport.height;
      NSImageView *previewImage = [NSImageView new];
      previewImage.imageScaling = NSImageScaleProportionallyUpOrDown;
      previewImage.imageAlignment = NSImageAlignTop;
      NSTextField *previewTitle = [NSTextField labelWithString:@""];
      previewTitle.font = [NSFont boldSystemFontOfSize:15];
      previewTitle.lineBreakMode = NSLineBreakByTruncatingTail;
      NSScrollView *previewText = [NSTextView scrollableTextView];
      previewText.drawsBackground = NO;
      previewText.autohidesScrollers = YES;
      NSTextView *previewBody = previewText.documentView;
      previewBody.editable = NO;
      previewBody.drawsBackground = NO;
      previewBody.font = [NSFont systemFontOfSize:13];
      previewBody.textColor = NSColor.labelColor;
      NSMutableDictionary<NSString *, NSImage *> *images =
          [NSMutableDictionary new];
      void (^show)(NSDictionary *) = ^(NSDictionary *info) {
        NSString *path = info[@"image"];
        NSImage *image = nil;
        if (path.length) {
          image = images[path];
          if (!image) {
            image = [[NSImage alloc] initWithContentsOfFile:path];
            if (image)
              images[path] = image;
          }
        }
        CGFloat textTop = height;
        previewImage.image = image;
        previewImage.hidden = image == nil;
        if (image) {
          CGFloat imageHeight = floor(height * 0.58);
          if (image.size.width > 0)
            imageHeight = MIN(imageHeight, ceil(previewWidth * image.size.height /
                                                image.size.width));
          previewImage.frame = NSMakeRect(previewX, height - imageHeight,
                                          previewWidth, imageHeight);
          textTop = height - imageHeight - 10;
        }
        previewTitle.stringValue = info[@"title"] ?: @"";
        previewTitle.frame = NSMakeRect(previewX, textTop - 22, previewWidth, 22);
        previewText.frame = NSMakeRect(previewX - 4, 0, previewWidth + 4,
                                       MAX(40, textTop - 30));
        previewBody.string = [info[@"description"] length]
                                 ? info[@"description"]
                                 : @"No description.";
        [previewBody scrollToBeginningOfDocument:nil];
      };
      auto exclusive = [](NSString *mode) {
        return [mode isEqual:@"SelectExactlyOne"] ||
               [mode isEqual:@"SelectAtMostOne"];
      };
      NSDictionary *rules = @{
        @"SelectAll" : @"All installed",
        @"SelectAny" : @"Choose any",
        @"SelectExactlyOne" : @"Choose one",
        @"SelectAtMostOne" : @"Choose one or none",
        @"SelectAtLeastOne" : @"Choose at least one"
      };
      NSDictionary *firstPreview = nil;
      NSMutableArray<NSDictionary *> *groups = [NSMutableArray new];
      for (NSXMLElement *group in ordered(child(step, @"optionalFileGroups"),
                                          @"group")) {
        NSString *mode = attr(group, @"type");
        check([@[
                @"SelectAll", @"SelectAny", @"SelectExactlyOne",
                @"SelectAtMostOne", @"SelectAtLeastOne"
              ] containsObject:mode],
              @"Unsupported FOMOD group type");
        bool radio = exclusive(mode);
        NSStackView *box = [NSStackView stackViewWithViews:@[]];
        box.orientation = NSUserInterfaceLayoutOrientationVertical;
        box.alignment = NSLayoutAttributeLeading;
        box.spacing = 4;
        NSTextField *heading = [NSTextField labelWithString:attr(group, @"name")];
        heading.font = [NSFont boldSystemFontOfSize:13];
        NSTextField *rule = [NSTextField labelWithString:rules[mode]];
        rule.font = [NSFont systemFontOfSize:11];
        rule.textColor = NSColor.secondaryLabelColor;
        [box addArrangedSubview:heading];
        [box addArrangedSubview:rule];
        [box setCustomSpacing:6 afterView:rule];
        NSMutableArray *options = [NSMutableArray new];
        for (NSXMLElement *plugin in ordered(child(group, @"plugins"),
                                             @"plugin")) {
          NSString *kind = model.type(plugin);
          check([@[
                  @"Required", @"Optional", @"Recommended", @"NotUsable",
                  @"CouldBeUsable"
                ] containsObject:kind],
                @"Unsupported FOMOD option type");
          XRModOptionButton *button = [XRModOptionButton new];
          [button setButtonType:radio ? NSButtonTypeRadio : NSButtonTypeSwitch];
          button.title = attr(plugin, @"name");
          button.lineBreakMode = NSLineBreakByTruncatingTail;
          NSString *description = child(plugin, @"description").stringValue;
          button.toolTip = description;
          bool required =
              [kind isEqual:@"Required"] || [mode isEqual:@"SelectAll"];
          button.enabled = !required && ![kind isEqual:@"NotUsable"];
          button.state = ([selections[@(index)] containsObject:plugin] ||
                          (!selections[@(index)] &&
                           ([kind isEqual:@"Recommended"] || required)))
                             ? NSControlStateValueOn
                             : NSControlStateValueOff;
          if (required)
            button.state = NSControlStateValueOn;
          if ([kind isEqual:@"NotUsable"])
            button.state = NSControlStateValueOff;
          [box addArrangedSubview:button];
          NSString *imagePath = @"";
          NSString *image = attr(child(plugin, @"image"), @"path");
          std::string safe;
          if (image.length &&
              xr_mod::safe_package_path(image.UTF8String, safe)) {
            // Descriptors commonly differ in case from archive entry names.
            fs::path asset = model.resolve(safe);
            std::error_code ec;
            if (!asset.empty() && fs::is_regular_file(asset, ec) &&
                fs::file_size(asset, ec) < 32 * 1024 * 1024)
              imagePath = str(asset.string());
          }
          NSDictionary *info = @{
            @"title" : button.title,
            @"description" : description ?: @"",
            @"image" : imagePath
          };
          if (!firstPreview)
            firstPreview = info;
          button.hovered = ^{
            show(info);
          };
          [options addObject:@{
            @"plugin" : plugin,
            @"button" : button,
            @"info" : info
          }];
        }
        id none = NSNull.null;
        if ([mode isEqual:@"SelectAtMostOne"]) {
          // Radio buttons cannot be cleared, so "none" is an explicit choice.
          NSButton *button = [NSButton radioButtonWithTitle:@"None"
                                                     target:nil
                                                     action:nil];
          [box addArrangedSubview:button];
          none = button;
        }
        [stack addArrangedSubview:box];
        [groups addObject:@{
          @"mode" : mode,
          @"name" : attr(group, @"name"),
          @"options" : options,
          @"none" : none
        }];
      }
      NSDictionary *priorFlags = [model.flags copy];
      auto updateTypes = [&model, groups, priorFlags]() {
        // Option model.flags can drive type dependencies within the same step.
        for (NSUInteger pass = 0; pass <= groups.count + 1; ++pass) {
          [model.flags setDictionary:priorFlags];
          for (NSDictionary *group in groups)
            for (NSDictionary *option in group[@"options"])
              if ([(NSButton *)option[@"button"] state] ==
                  NSControlStateValueOn)
                for (NSXMLElement *flag in children(
                         child(option[@"plugin"], @"conditionFlags"), @"flag"))
                  model.flags[attr(flag, @"name")] = flag.stringValue ?: @"";
          bool changed = false;
          for (NSDictionary *group in groups)
            for (NSDictionary *option in group[@"options"]) {
              NSButton *button = option[@"button"];
              NSString *kind = model.type(option[@"plugin"]);
              bool required = [kind isEqual:@"Required"] ||
                              [group[@"mode"] isEqual:@"SelectAll"];
              bool unusable = [kind isEqual:@"NotUsable"];
              button.enabled = !required && !unusable;
              auto state = unusable   ? NSControlStateValueOff
                           : required ? NSControlStateValueOn
                                      : button.state;
              changed |= state != button.state;
              button.state = state;
            }
          if (!changed)
            break;
        }
      };
      // Single-choice groups keep one selection: a forced (required) option
      // wins, otherwise the first selected; "choose one" falls back to the
      // first usable option and "one or none" to None.
      auto settle = [groups, exclusive]() {
        for (NSDictionary *group in groups) {
          NSString *mode = group[@"mode"];
          if (!exclusive(mode))
            continue;
          NSButton *keep = nil, *first = nil;
          for (NSDictionary *option in group[@"options"]) {
            NSButton *button = option[@"button"];
            if (!first && button.enabled)
              first = button;
            if (button.state == NSControlStateValueOn &&
                (!keep || (keep.enabled && !button.enabled)))
              keep = button;
          }
          if (!keep && [mode isEqual:@"SelectExactlyOne"] && first) {
            first.state = NSControlStateValueOn;
            keep = first;
          }
          for (NSDictionary *option in group[@"options"]) {
            NSButton *button = option[@"button"];
            if (button != keep && button.enabled)
              button.state = NSControlStateValueOff;
          }
          if (group[@"none"] != NSNull.null)
            [(NSButton *)group[@"none"]
                setState:keep ? NSControlStateValueOff : NSControlStateValueOn];
        }
      };
      auto refresh = [updateTypes, settle]() {
        updateTypes();
        settle();
        updateTypes();
      };
      XRModOptionTarget *target = [XRModOptionTarget new];
      target.changed = ^(NSButton *sender) {
        for (NSDictionary *group in groups) {
          bool owner = group[@"none"] == sender;
          NSDictionary *picked = nil;
          for (NSDictionary *option in group[@"options"])
            if (option[@"button"] == sender)
              picked = option;
          if (!owner && !picked)
            continue;
          if (picked)
            show(picked[@"info"]);
          if (exclusive(group[@"mode"]) && sender.state == NSControlStateValueOn)
            for (NSDictionary *option in group[@"options"]) {
              NSButton *button = option[@"button"];
              if (button != sender && button.enabled)
                button.state = NSControlStateValueOff;
            }
        }
        refresh();
      };
      for (NSDictionary *group in groups) {
        for (NSDictionary *option in group[@"options"]) {
          NSButton *button = option[@"button"];
          button.target = target;
          button.action = @selector(change:);
        }
        if (group[@"none"] != NSNull.null) {
          [(NSButton *)group[@"none"] setTarget:target];
          [(NSButton *)group[@"none"] setAction:@selector(change:)];
        }
      }
      refresh();
      NSScrollView *list = choice_scroll(stack, NSMakeSize(listWidth, height));
      list.frame = NSMakeRect(0, 0, listWidth, height);
      NSBox *divider = [[NSBox alloc]
          initWithFrame:NSMakeRect(listWidth + 8, 0, 1, height)];
      divider.boxType = NSBoxSeparator;
      NSView *pane = [[NSView alloc]
          initWithFrame:NSMakeRect(0, 0, viewport.width, height)];
      for (NSView *view in @[ list, divider, previewImage, previewTitle, previewText ])
        [pane addSubview:view];
      show(firstPreview ?: @{});
      NSAlert *alert = [NSAlert new];
      alert.messageText = attr(step, @"name", @"Installer choices");
      alert.informativeText = @"Hover or click an option to preview it. "
                              @"Locked choices are required or unavailable.";
      alert.accessoryView = pane;
      [alert addButtonWithTitle:@"Next"];
      [alert addButtonWithTitle:@"Cancel"];
      if (index > 0)
        [alert addButtonWithTitle:@"Back"];
      if (visited.empty() || visited.back() != index)
        visited.push_back(index);
      NSInteger response = present(alert);
      if (response == NSAlertSecondButtonReturn)
        return {};
      if (response == NSAlertThirdButtonReturn) {
        if (visited.size() > 1) {
          visited.pop_back();
          index = visited.back();
        }
        continue;
      }
      refresh();
      NSMutableArray *selected = [NSMutableArray new];
      NSMutableArray<NSString *> *problems = [NSMutableArray new];
      for (NSDictionary *g in groups) {
        NSUInteger count = 0;
        for (NSDictionary *option in g[@"options"])
          if ([(NSButton *)option[@"button"] state] == NSControlStateValueOn) {
            ++count;
            [selected addObject:option[@"plugin"]];
          }
        NSString *mode = g[@"mode"];
        if (([mode isEqual:@"SelectExactlyOne"] && count != 1) ||
            ([mode isEqual:@"SelectAtMostOne"] && count > 1) ||
            ([mode isEqual:@"SelectAtLeastOne"] && count < 1))
          [problems addObject:[NSString stringWithFormat:@"%@: %@ (%lu selected)",
                                                         g[@"name"],
                                                         [rules[mode] lowercaseString],
                                                         (unsigned long)count]];
      }
      selections[@(index)] = selected;
      if (problems.count) {
        NSAlert *warning = [NSAlert new];
        warning.messageText = @"Some groups need a different selection";
        warning.informativeText = [problems componentsJoinedByString:@"\n"];
        present(warning);
        continue;
      }
      ++index;
    }
    auto mapping = model.mapping(steps, selections);
    std::vector<std::string> extraFiles;
    for (const auto &entry : mapping) {
      auto first = fs::path(entry.first).begin()->string();
      NSString *name = str(first).lowercaseString;
      if (![name isEqual:@"gamedata"] && ![name isEqual:@"db"] &&
          ![name isEqual:@"appdata"])
        extraFiles.push_back(entry.first);
    }
    if (extraFiles.empty())
      return mapping;

    NSAlert *review = [NSAlert new];
    review.messageText = @"Review additional files";
    review.informativeText =
        @"These files are outside gamedata, db and appdata. They will be kept "
         "inside the installed mod folder. Uncheck any files you want to exclude.";
    NSStackView *stack = [NSStackView stackViewWithViews:@[]];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeLeading;
    NSMutableArray<NSButton *> *buttons = [NSMutableArray new];
    for (const auto &path : extraFiles) {
      NSButton *button = [NSButton checkboxWithTitle:str(path) target:nil action:nil];
      button.state = NSControlStateValueOn;
      button.lineBreakMode = NSLineBreakByTruncatingMiddle;
      button.toolTip = str(path);
      [stack addArrangedSubview:button];
      [buttons addObject:button];
    }
    NSScrollView *scroll = choice_scroll(stack, choice_viewport());
    NSView *pane = [[NSView alloc] initWithFrame:scroll.frame];
    [pane addSubview:scroll];
    review.accessoryView = pane;
    [review addButtonWithTitle:@"Continue"];
    [review addButtonWithTitle:@"Cancel"];
    if (present(review) != NSAlertFirstButtonReturn)
      return {};
    for (NSUInteger i = 0; i < buttons.count; ++i)
      if (buttons[i].state != NSControlStateValueOn)
        mapping.erase(extraFiles[i]);
    return mapping;
}
} // namespace
std::map<std::string, std::string>
xr_choose_mod_content(const fs::path &stage, const xr_mod::Layout &layout,
                      const std::function<int(const std::string &)> &activeFile,
                      std::string &error,
                      const std::function<NSInteger(NSAlert *)> &present) {
  try {
    if (!layout.fomod.empty()) {
      FomodModel f;
      f.stage = stage;
      f.active = activeFile;
      auto presenter = present ? present : [](NSAlert *alert) { return [alert runModal]; };
      return choose_fomod(f, layout, presenter);
    }
    if (!layout.simple_root.empty() && !layout.wizard)
      return xr_mod::map_subpackages(stage, {layout.simple_root}, error);
    auto subpackages = layout.subpackages;
    if (subpackages.empty() && !layout.simple_root.empty())
      subpackages.push_back(layout.simple_root);
    check(!subpackages.empty(),
          @"No supported gamedata/db root. Nested archives and executable "
          @"installers need manual preparation.");
    NSAlert *alert = [NSAlert new];
    alert.messageText = @"Select subpackages";
    alert.informativeText =
        layout.wizard ? @"This BAIN package has a wizard. Script execution is "
                        @"unavailable; choose subpackages manually. Later "
                        @"names override earlier names."
                      : @"Choose main content and optional patches. Later "
                        @"names override earlier names.";
    NSStackView *stack = [NSStackView stackViewWithViews:@[]];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeLeading;
    NSMutableArray<NSButton *> *buttons = [NSMutableArray new];
    for (auto &name : subpackages) {
      NSButton *b = [NSButton checkboxWithTitle:str(name)
                                         target:nil
                                         action:nil];
      [stack addArrangedSubview:b];
      [buttons addObject:b];
    }
    NSScrollView *scroll = choice_scroll(stack, choice_viewport());
    alert.accessoryView = scroll;
    [alert addButtonWithTitle:@"Continue"];
    [alert addButtonWithTitle:@"Cancel"];
    if ((present ? present(alert) : [alert runModal]) !=
        NSAlertFirstButtonReturn)
      return {};
    std::vector<std::string> selected;
    for (NSUInteger i = 0; i < buttons.count; ++i)
      if (buttons[i].state == NSControlStateValueOn)
        selected.push_back(subpackages[i]);
    return xr_mod::map_subpackages(stage, selected, error);
  } catch (const std::exception &e) {
    error = e.what();
    return {};
  }
}

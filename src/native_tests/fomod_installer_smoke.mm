#import "xr_mod_installer.h"
#include <algorithm>
#include <set>
#include <fstream>
#include <iostream>
#include <unistd.h>
namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x)) {                                                                \
      std::cerr << __LINE__ << ": " << #x << "\n";                             \
      ++failures;                                                              \
    }                                                                          \
  } while (0)
void write(const fs::path &p, const std::string &s) {
  fs::create_directories(p.parent_path());
  std::ofstream(p) << s;
}
void select(NSView *view, NSString *title, bool enabled) {
  if ([view isKindOfClass:NSButton.class] &&
      [[(NSButton *)view title] isEqual:title])
    [(NSButton *)view
        setState:enabled ? NSControlStateValueOn : NSControlStateValueOff];
  for (NSView *child in view.subviews)
    select(child, title, enabled);
}
// Choice pages are a pane: the option list scroll view, a divider and a preview
// (image, title, scrollable text) of the hovered or clicked option.
NSScrollView *choice_list(NSAlert *alert) {
  NSScrollView *list = (NSScrollView *)alert.accessoryView.subviews.firstObject;
  CHECK([list isKindOfClass:NSScrollView.class]);
  return list;
}
// Counts visible preview images; the preview image view is hidden without an image.
void previews(NSView *view, int &count) {
  if (view.hidden)
    return;
  if ([view isKindOfClass:NSImageView.class]) {
    CHECK([(NSImageView *)view image] != nil);
    CHECK(view.frame.size.width > 0);
    ++count;
  }
  for (NSView *child in view.subviews)
    previews(child, count);
}
int main(int argc, const char **argv) {
  @autoreleasepool {
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
    char pattern[] = "/tmp/fomod-fixture-XXXXXX";
    fs::path root = mkdtemp(pattern);
    if (argc > 1) {
      std::atomic_bool cancel{false}; std::string error;
      xr_mod::PackageStage package;
      fs::create_directories(root / "mods");
      if (!package.prepare(argv[1], (root / "mods").string(), cancel, error)) {
        std::cerr << error << "\n"; fs::remove_all(root); return 1;
      }
      std::set<std::string> previews;
      auto key = [](std::string path) {
        std::transform(path.begin(), path.end(), path.begin(),
                       [](unsigned char c) { return std::tolower(c); });
        return path;
      };
      for (const auto &entry : fs::recursive_directory_iterator(package.root())) {
        if (!entry.is_regular_file() || key(entry.path().filename().string()) != "moduleconfig.xml")
          continue;
        auto descriptor = [[NSXMLDocument alloc]
            initWithContentsOfURL:[NSURL fileURLWithPath:@(entry.path().c_str())]
            options:NSXMLNodeLoadExternalEntitiesNever error:nil];
        for (NSXMLElement *image in [descriptor nodesForXPath:@"//image | //moduleImage" error:nil]) {
          std::string rel;
          if (xr_mod::safe_package_path([image attributeForName:@"path"].stringValue.UTF8String ?: "", rel))
            previews.insert(key((entry.path().parent_path().parent_path() / rel)
                                    .lexically_relative(package.root()).generic_string()));
        }
      }
      for (const auto& entry : fs::recursive_directory_iterator(package.root())) {
        auto path = key(entry.path().lexically_relative(package.root()).generic_string());
        if (entry.is_regular_file() && path.find("/fomod/") == std::string::npos &&
            path.rfind("fomod/", 0) != 0 && !previews.count(path))
          CHECK(entry.file_size() == 0);
      }
      auto layout = xr_mod::inspect_layout(package.root());
      auto mapping = xr_choose_mod_content(package.root(), layout, [](auto &) { return -1; }, error,
                                           [&](NSAlert *alert) {
                                             select(alert.accessoryView, @"None", true);
                                             if (argc > 2) select(alert.accessoryView, @(argv[2]), true);
                                             [alert layout];
                                             auto scroll = choice_list(alert);
                                             [scroll.documentView layoutSubtreeIfNeeded];
                                             CHECK(alert.accessoryView.frame.size.width > 520);
                                             CHECK(scroll.frame.size.height <= 640);
                                             CHECK(scroll.documentView.isFlipped);
                                             NSStackView* choices = (NSStackView*)scroll.documentView.subviews.firstObject;
                                             for (NSView* option in choices.arrangedSubviews)
                                               CHECK(NSContainsRect(NSInsetRect(choices.bounds, -4, -4), option.frame));
                                             NSView* last = choices.arrangedSubviews.lastObject;
                                             [last scrollRectToVisible:last.bounds];
                                             CHECK(NSIntersectsRect([last convertRect:last.bounds toView:scroll.documentView], scroll.documentVisibleRect));
                                             if (argc > 3) {
                                               [scroll.contentView scrollToPoint:NSZeroPoint];
                                               NSView* view = alert.window.contentView;
                                               NSBitmapImageRep* bitmap = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
                                               [view cacheDisplayInRect:view.bounds toBitmapImageRep:bitmap];
                                               NSString* output = [@(argv[3]) stringByAppendingPathComponent:[alert.messageText stringByAppendingString:@".png"]];
                                               [[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:output atomically:YES];
                                             }
                                             return NSAlertFirstButtonReturn;
                                           });
      if (!error.empty()) std::cerr << error << "\n";
      CHECK(error.empty() && !mapping.empty());
      std::cout << mapping.size() << " package files selected without publishing\n";
      fs::remove_all(root);
      return failures ? 1 : 0;
    }
    std::string error;
    write(root / "wrapper/main/gamedata/a", "main");
    write(root / "wrapper/option/gamedata/a", "option");
    write(root / "wrapper/conditional/gamedata/flag", "flag");
    std::string xml =
        R"(<config><moduleName>Fixture</moduleName><requiredInstallFiles><folder source="main" destination="" priority="0"/></requiredInstallFiles>
 <installSteps order="Explicit"><installStep name="First"><optionalFileGroups order="Explicit"><group name="One" type="SelectExactlyOne"><plugins order="Explicit">
 <plugin name="Option"><description>Option description</description><files><folder source="OPTION" destination="" priority="1"/></files><conditionFlags><flag name="chosen">yes</flag></conditionFlags><typeDescriptor><type name="Recommended"/></typeDescriptor></plugin>
 </plugins></group></optionalFileGroups></installStep>
 <installStep name="Second"><visible><flagDependency flag="chosen" value="yes"/></visible><optionalFileGroups order="Explicit"><group name="Required" type="SelectAll"><plugins order="Explicit"><plugin name="Base"><files><file source="main/gamedata/a" destination="gamedata/required"/></files><typeDescriptor><type name="Required"/></typeDescriptor></plugin></plugins></group></optionalFileGroups></installStep></installSteps>
 <conditionalFileInstalls><patterns><pattern><dependencies operator="And"><flagDependency flag="chosen" value="yes"/><fileDependency file="gamedata/installed" state="Active"/></dependencies><files><folder source="conditional" destination=""/></files></pattern></patterns></conditionalFileInstalls></config>)";
    write(root / "wrapper/fomod/ModuleConfig.xml", xml);
    auto layout = xr_mod::inspect_layout(root);
    CHECK(!layout.fomod.empty());
    int pages = 0;
    auto result = xr_choose_mod_content(
        root, layout,
        [](const std::string &path) {
          return path == "gamedata/installed" ? 1 : -1;
        },
        error,
        [&](NSAlert *alert) {
          ++pages;
          return NSAlertFirstButtonReturn;
        });
    CHECK(error.empty());
    CHECK(pages == 2);
    CHECK(result.size() == 3);
    CHECK(result["gamedata/a"] == "wrapper/option/gamedata/a");
    CHECK(result["gamedata/flag"] == "wrapper/conditional/gamedata/flag");
    CHECK(result["gamedata/required"] == "wrapper/main/gamedata/a");
    // UTF-16 descriptors from Windows FOMOD tools, with both byte orders.
    for (auto encoding : {NSUTF16LittleEndianStringEncoding, NSUTF16BigEndianStringEncoding}) {
      NSString* source = [@"\uFEFF" stringByAppendingString:@(xml.c_str())];
      NSData* encoded = [source dataUsingEncoding:encoding];
      CHECK([encoded writeToFile:@((root / "wrapper/fomod/ModuleConfig.xml").c_str()) atomically:YES]);
      error.clear();
      auto unicode = xr_choose_mod_content(root, layout, [](auto &) { return 1; }, error,
                                           [](NSAlert *) { return NSAlertFirstButtonReturn; });
      CHECK(error.empty() && unicode == result);
      source = [@"\uFEFF<!DOCTYPE config [<!ENTITY x SYSTEM 'file:///etc/passwd'>]>" stringByAppendingString:@(xml.c_str())];
      encoded = [source dataUsingEncoding:encoding];
      CHECK([encoded writeToFile:@((root / "wrapper/fomod/ModuleConfig.xml").c_str()) atomically:YES]);
      error.clear();
      auto rejected = xr_choose_mod_content(root, layout, [](auto &) { return 1; }, error,
                                            [](NSAlert *) { return NSAlertFirstButtonReturn; });
      CHECK(!error.empty() && rejected.empty());
    }
    write(root / "wrapper/fomod/ModuleConfig.xml", xml);
    // Additional files are retained by default and can be excluded in review.
    write(root / "wrapper/README.md", "readme");
    write(root / "wrapper/meta.ini", "metadata");
    write(root / "wrapper/LICENSE.txt", "license");
    for (auto destination : {"README.md", "meta.ini", "LICENSE.txt", "CREDITS.txt", "tool.exe",
                             "docs/notes.txt", "meta.ini/child", "../escape", "/absolute",
                             "\\absolute", "C:\\absolute", "docs/../../escape"}) {
      write(root / "wrapper/fomod/ModuleConfig.xml",
            "<config><requiredInstallFiles><file source='README.md' destination='" +
                std::string(destination) + "'/></requiredInstallFiles></config>");
      error.clear();
      auto mapped = xr_choose_mod_content(root, layout, [](auto &) { return -1; },
                                         error, [](NSAlert *) { return NSAlertFirstButtonReturn; });
      std::string dest(destination);
      bool allowed = dest.find("..") == std::string::npos &&
                     dest.front() != '/' && dest.front() != '\\' &&
                     dest.find(':') == std::string::npos;
      CHECK(allowed ? error.empty() && mapped.count(destination) == 1
                    : !error.empty() && mapped.empty());
    }
    write(root / "wrapper/fomod/ModuleConfig.xml",
          "<config><requiredInstallFiles>"
          "<file source='README.md' destination='CREDITS.txt'/>"
          "<file source='README.md' destination='docs/notes.txt'/>"
          "<file source='README.md' destination='gamedata/required'/>"
          "</requiredInstallFiles></config>");
    error.clear();
    int reviews = 0;
    auto filtered = xr_choose_mod_content(root, layout, [](auto &) { return -1; }, error,
        [&](NSAlert *alert) {
          ++reviews;
          CHECK([alert.messageText isEqual:@"Review additional files"]);
          select(alert.accessoryView, @"CREDITS.txt", false);
          return NSAlertFirstButtonReturn;
        });
    CHECK(error.empty() && reviews == 1);
    CHECK(filtered.size() == 2 && filtered.count("gamedata/required") == 1 &&
          filtered.count("docs/notes.txt") == 1 && filtered.count("CREDITS.txt") == 0);
    auto cancelled = xr_choose_mod_content(root, layout, [](auto &) { return -1; }, error,
        [](NSAlert *) { return NSAlertSecondButtonReturn; });
    CHECK(error.empty() && cancelled.empty());
    // Preview lookup accepts mixed-case Windows paths. Missing images stay optional.
    fs::create_directories(root / "wrapper/Images");
    NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc]
        initWithBitmapDataPlanes:nullptr pixelsWide:2 pixelsHigh:2 bitsPerSample:8
        samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
        bytesPerRow:0 bitsPerPixel:0];
    [[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
        writeToFile:[NSString stringWithUTF8String:(root / "wrapper/Images/Preview.PNG").c_str()]
        atomically:YES];
    std::string previewXml = xml;
    previewXml.insert(previewXml.find("<description>"),
                      "<image path='images\\preview.png'/>");
    write(root / "wrapper/fomod/ModuleConfig.xml", previewXml);
    error.clear();
    int imageCount = 0;
    result = xr_choose_mod_content(root, layout, [](auto &) { return -1; }, error,
        [&](NSAlert *alert) {
          [alert layout];
          auto scroll = choice_list(alert);
          [scroll.documentView layoutSubtreeIfNeeded];
          CHECK(scroll.documentView.isFlipped);
          CHECK(scroll.documentView.subviews.firstObject.frame.origin.y == 0);
          CHECK(scroll.documentView.subviews.firstObject.frame.size.height < 640);
          previews(alert.accessoryView, imageCount);
          return NSAlertFirstButtonReturn;
        });
    CHECK(error.empty() && imageCount == 1);
    // Missing previews are optional, and long pages remain scrollable from the top.
    std::string longXml = previewXml;
    auto groupStart = longXml.find("<group name=\"One\"");
    auto groupEnd = longXml.find("</group>", groupStart) + 8;
    auto repeatedGroup = longXml.substr(groupStart, groupEnd - groupStart);
    for (int i = 0; i < 10; ++i)
      longXml.insert(groupStart, repeatedGroup);
    fs::remove(root / "wrapper/Images/Preview.PNG");
    write(root / "wrapper/fomod/ModuleConfig.xml", longXml);
    error.clear();
    imageCount = 0;
    result = xr_choose_mod_content(root, layout, [](auto &) { return -1; }, error,
        [&](NSAlert *alert) {
          [alert layout];
          auto scroll = choice_list(alert);
          CHECK(scroll.frame.size.height <= 640);
          CHECK(alert.accessoryView.frame.size.width > 520);
          CHECK(scroll.contentView.bounds.origin.y == 0);
          if ([alert.messageText isEqual:@"First"])
            CHECK(scroll.documentView.frame.size.height > scroll.frame.size.height);
          previews(alert.accessoryView, imageCount);
          return NSAlertFirstButtonReturn;
        });
    CHECK(error.empty() && imageCount == 0);
    write(root / "wrapper/fomod/ModuleConfig.xml", xml);
    // Back skips invisible steps and revisits the previous visible page.
    std::string hiddenXml = xml;
    auto second = hiddenXml.find("<installStep name=\"Second\">");
    hiddenXml.insert(second,
                     "<installStep name=\"Hidden\"><visible><flagDependency "
                     "flag=\"never\" value=\"yes\"/></visible></installStep>");
    write(root / "wrapper/fomod/ModuleConfig.xml", hiddenXml);
    error.clear();
    int visits = 0;
    result = xr_choose_mod_content(
        root, layout,
        [](const std::string &path) {
          return path == "gamedata/installed" ? 1 : -1;
        },
        error,
        [&](NSAlert *alert) {
          ++visits;
          return visits == 2 ? NSAlertThirdButtonReturn
                             : NSAlertFirstButtonReturn;
        });
    CHECK(visits == 4 && error.empty() && result.size() == 3);
    write(root / "wrapper/fomod/ModuleConfig.xml", xml);
    error.clear();
    result = xr_choose_mod_content(
        root, layout, [](auto &) { return -1; }, error,
        [](NSAlert *) { return NSAlertSecondButtonReturn; });
    CHECK(result.empty() && error.empty());
    std::string allModes =
        R"(<config><moduleName>Modes</moduleName><installSteps order="Explicit"><installStep name="Modes"><optionalFileGroups order="Explicit">)";
    for (auto mode : {"SelectAll", "SelectAny", "SelectExactlyOne",
                      "SelectAtMostOne", "SelectAtLeastOne"})
      allModes +=
          "<group name=\"" + std::string(mode) + "\" type=\"" + mode +
          "\"><plugins order=\"Explicit\"><plugin name=\"" + mode +
          "\"><files><file source=\"main/gamedata/a\" destination=\"gamedata/" +
          mode +
          "\"/></files><typeDescriptor><type "
          "name=\"Recommended\"/></typeDescriptor></plugin></plugins></group>";
    allModes += "</optionalFileGroups></installStep></installSteps></config>";
    write(root / "wrapper/fomod/ModuleConfig.xml", allModes);
    error.clear();
    result = xr_choose_mod_content(
        root, layout, [](auto &) { return -1; }, error,
        [](NSAlert *) { return NSAlertFirstButtonReturn; });
    CHECK(error.empty() && result.size() == 5);
    std::string bad = "<!DOCTYPE config [<!ENTITY bad SYSTEM "
                      "'file:///etc/passwd'>]><config><moduleName>&bad;</"
                      "moduleName></config>";
    write(root / "wrapper/fomod/ModuleConfig.xml", bad);
    error.clear();
    result = xr_choose_mod_content(
        root, layout, [](auto &) { return -1; }, error,
        [](NSAlert *) { return NSAlertFirstButtonReturn; });
    CHECK(result.empty() && !error.empty());
    write(root / "wrapper/fomod/ModuleConfig.xml",
          "<config><moduleDependencies><gameDependency "
          "version='1'/></moduleDependencies></config>");
    error.clear();
    result = xr_choose_mod_content(
        root, layout, [](auto &) { return -1; }, error,
        [](NSAlert *) { return NSAlertFirstButtonReturn; });
    CHECK(result.empty() && !error.empty());
    // Malformed paths cannot produce a publishable mapping.
    write(root / "wrapper/fomod/ModuleConfig.xml",
          "<config><requiredInstallFiles><file source='../escape' "
          "destination='gamedata/a'/></requiredInstallFiles></config>");
    error.clear();
    result = xr_choose_mod_content(
        root, layout, [](auto &) { return -1; }, error,
        [](NSAlert *) { return NSAlertFirstButtonReturn; });
    CHECK(result.empty() && !error.empty());
    // BAIN manual subpackage choices reuse the same presenter and mapping.
    fs::remove_all(root / "wrapper");
    write(root / "00 Main/gamedata/a", "main");
    write(root / "01 Patch/gamedata/a", "patch");
    write(root / "wizard.txt", "must not execute");
    layout = xr_mod::inspect_layout(root);
    error.clear();
    result = xr_choose_mod_content(
        root, layout, [](auto &) { return -1; }, error,
        [](NSAlert *alert) {
          select(alert.accessoryView, @"00 Main", true);
          select(alert.accessoryView, @"01 Patch", true);
          return NSAlertFirstButtonReturn;
        });
    CHECK(error.empty() && result["gamedata/a"] == "01 Patch/gamedata/a");
    // Optional real-package regression: all choices, publish only into a fixture.
    if (argc > 1) {
      fs::create_directories(root / "mods");
      std::atomic_bool cancel{false};
      xr_mod::PackageStage package;
      error.clear();
      CHECK(package.unpack(argv[1], (root / "mods").string(), cancel, error));
      auto packageLayout = xr_mod::inspect_layout(package.root());
      for (int variant = 0; variant < 4; ++variant) {
        int page = 0;
        error.clear();
        auto mapping = xr_choose_mod_content(package.root(), packageLayout,
            [](auto &) { return -1; }, error, [&](NSAlert *alert) {
              if (page++ == 0) {
                select(alert.accessoryView, @"Default GAMMA pricing", !(variant & 1));
                select(alert.accessoryView, @"Increased flashlight prices", variant & 1);
              } else {
                select(alert.accessoryView, @"Normal flashlight textures", !(variant & 2));
                select(alert.accessoryView, @"Tan flashlight textures", variant & 2);
              }
              return NSAlertFirstButtonReturn;
            });
        CHECK(error.empty() && page == 2);
        CHECK(mapping.count("README.md") && mapping.count("meta.ini"));
        auto pricing = mapping.find("gamedata/configs/mod_system_zzz_utlf_pricing.ltx");
        CHECK(pricing != mapping.end());
        if (pricing != mapping.end())
          CHECK((pricing->second.find("/increased/") != std::string::npos) == bool(variant & 1));
        auto texture = mapping.find("gamedata/textures/wpn/accessories/x300.dds");
        CHECK(texture != mapping.end());
        if (texture != mapping.end())
          CHECK((texture->second.find("/tan/") != std::string::npos) == bool(variant & 2));
        auto name = "variant-" + std::to_string(variant);
        CHECK(package.publish(name, mapping, (root / "mods").string(), cancel, error));
        CHECK(fs::is_regular_file(root / "mods" / name / "README.md"));
        CHECK(fs::is_regular_file(root / "mods" / name / "meta.ini"));
      }
    }
    fs::remove_all(root);
    if (!failures)
      std::cout << "FOMOD mappings/flags/groups/containment/cancel and BAIN "
                   "manual selection passed\n";
    return failures ? 1 : 0;
  }
}

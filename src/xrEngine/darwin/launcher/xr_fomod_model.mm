#include "xr_fomod_model.h"
#include <algorithm>
#include <stdexcept>

namespace xr_fomod {
void check(bool v, NSString *message) {
  if (!v)
    throw std::runtime_error(message.UTF8String);
}
NSString *str(const std::string &s) {
  return [NSString stringWithUTF8String:s.c_str()];
}
NSString *attr(NSXMLElement *e, NSString *key, NSString *fallback) {
  return [e attributeForName:key].stringValue ?: fallback;
}
NSArray<NSXMLElement *> *children(NSXMLElement *e, NSString *name) {
  return [e elementsForName:name];
}
NSXMLElement *child(NSXMLElement *e, NSString *name) {
  return children(e, name).firstObject;
}
NSArray<NSXMLElement *> *ordered(NSXMLElement *e, NSString *name) {
  auto values = children(e, name);
  NSString *order = attr(e, @"order", @"Ascending");
  if ([order isEqual:@"Explicit"])
    return values;
  check([order isEqual:@"Ascending"] || [order isEqual:@"Descending"],
        @"Unsupported FOMOD ordering");
  return [values sortedArrayUsingComparator:^NSComparisonResult(
                     NSXMLElement *a, NSXMLElement *b) {
    auto r = [attr(a, @"name") compare:attr(b, @"name")];
    return [order isEqual:@"Descending"] ? (NSComparisonResult)-r : r;
  }];
}
bool FomodModel::dependency(NSXMLElement *e) {
    if (!e)
      return true;
    NSString *name = e.name;
    if ([name isEqual:@"flagDependency"])
      return [flags[attr(e, @"flag")] isEqual:attr(e, @"value")];
    if ([name isEqual:@"fileDependency"]) {
      NSString *state = attr(e, @"state");
      check([state isEqual:@"Active"] || [state isEqual:@"Inactive"] ||
                [state isEqual:@"Missing"],
            @"Unsupported FOMOD file state");
      int found = active(attr(e, @"file").UTF8String);
      return [state isEqual:@"Active"]     ? found == 1
             : [state isEqual:@"Inactive"] ? found == 0
                                           : found < 0;
    }
    check([name isEqual:@"dependencies"] ||
              [name isEqual:@"moduleDependencies"] || [name isEqual:@"visible"],
          @"Unsupported FOMOD dependency (game/manager versions are not "
          @"available)");
    NSString *op = attr(e, @"operator", @"And");
    check([op isEqual:@"And"] || [op isEqual:@"Or"],
          @"Invalid FOMOD dependency operator");
    bool andOp = [op isEqual:@"And"], result = andOp;
    for (NSXMLNode *n in e.children)
      if (n.kind == NSXMLElementKind) {
        bool v = dependency((NSXMLElement *)n);
        result = andOp ? (result && v) : (result || v);
      }
    return result;
  }
NSString* FomodModel::type(NSXMLElement *plugin) {
    auto d = child(plugin, @"typeDescriptor");
    if (auto t = child(d, @"type"))
      return attr(t, @"name");
    auto dependent = child(d, @"dependencyType");
    NSString *result =
        attr(child(dependent, @"defaultType"), @"name", @"Optional");
    for (NSXMLElement *p in children(child(dependent, @"patterns"), @"pattern"))
      if (dependency(child(p, @"dependencies"))) {
        result = attr(child(p, @"type"), @"name");
        break;
      }
    return result;
  }
fs::path FomodModel::resolve(const fs::path &rel) {
  fs::path walk = root;
  std::error_code ec;
  for (const auto &c : rel) {
    auto key = walk.string();
    auto found = dirCache.find(key);
    if (found == dirCache.end()) {
      std::unordered_map<std::string, fs::path> entries;
      for (fs::directory_iterator i(walk, ec), end; !ec && i != end; i.increment(ec)) {
        std::string k = str(i->path().filename().string()).lowercaseString.UTF8String;
        entries.emplace(std::move(k), i->path());
      }
      found = dirCache.emplace(std::move(key), std::move(entries)).first;
    }
    std::string wanted = str(c.string()).lowercaseString.UTF8String;
    auto child = found->second.find(wanted);
    if (child == found->second.end())
      return {};
    walk = child->second;
  }
  return walk;
}
void FomodModel::files(NSXMLElement *list,
             std::vector<std::tuple<int, std::string, std::string>> &items) {
    for (NSXMLNode *n in list.children) {
      if (n.kind != NSXMLElementKind)
        continue;
      auto e = (NSXMLElement *)n;
      bool folder = [e.name isEqual:@"folder"];
      check(folder || [e.name isEqual:@"file"],
            @"Unsupported FOMOD install mapping");
      std::string src, dst;
      NSString *source = attr(e, @"source");
      NSString *destination = attr(e, @"destination");
      check(xr_mod::safe_package_path(source.UTF8String, src),
            @"Unsafe FOMOD source path");
      if (destination.length) {
        std::string raw_dst = destination.UTF8String;
        check(!raw_dst.empty() && raw_dst.front() != '/' && raw_dst.front() != '\\',
              @"Unsafe FOMOD destination path");
        while (!raw_dst.empty() && (raw_dst.back() == '/' || raw_dst.back() == '\\'))
          raw_dst.pop_back();
        if (!raw_dst.empty() && raw_dst != ".") {
          check(xr_mod::safe_package_path(raw_dst, dst),
                @"Unsafe FOMOD destination path");
        }
      }
      if (!folder && dst.empty())
        dst = fs::path(src).filename().string();
      auto path = resolve(src);
      check(!path.empty(), @"FOMOD source file is missing");
      int priority = attr(e, @"priority", @"0").intValue;
      if (folder) {
        check(fs::is_directory(path), @"FOMOD source folder is missing");
        for (auto &f : fs::recursive_directory_iterator(path))
          if (f.is_regular_file())
            items.emplace_back(
                priority,
                (fs::path(dst) / f.path().lexically_relative(path))
                    .generic_string(),
                f.path().lexically_relative(stage).generic_string());
      } else {
        check(fs::is_regular_file(path), @"FOMOD source file is missing");
        items.emplace_back(priority, dst,
                           path.lexically_relative(stage).generic_string());
      }
    }
  }

void FomodModel::load(const xr_mod::Layout& layout)
{
    auto descriptor = stage / layout.fomod;
    root = descriptor.parent_path().parent_path();
    check(fs::file_size(descriptor) <= 2 * 1024 * 1024,
          @"FOMOD descriptor is too large");
    NSData *data = [NSData dataWithContentsOfFile:str(descriptor.string())];
    const auto *bytes = (const unsigned char *)data.bytes;
    NSStringEncoding encoding = NSUTF8StringEncoding;
    if (data.length >= 2 && bytes[0] == 0xff && bytes[1] == 0xfe)
      encoding = NSUTF16LittleEndianStringEncoding;
    else if (data.length >= 2 && bytes[0] == 0xfe && bytes[1] == 0xff)
      encoding = NSUTF16BigEndianStringEncoding;
    else if (data.length >= 4 && bytes[0] == '<' && bytes[1] == 0 && bytes[3] == 0)
      encoding = NSUTF16LittleEndianStringEncoding;
    else if (data.length >= 4 && bytes[0] == 0 && bytes[1] == '<' && bytes[2] == 0)
      encoding = NSUTF16BigEndianStringEncoding;
    NSString *raw = [[NSString alloc] initWithData:data encoding:encoding];
    check(raw != nil &&
              [raw rangeOfCharacterFromSet:[NSCharacterSet characterSetWithRange:NSMakeRange(0, 1)]].location == NSNotFound,
          @"FOMOD XML must use UTF-8 or UTF-16 encoding");
    check([raw rangeOfString:@"<!DOCTYPE" options:NSCaseInsensitiveSearch]
                      .location == NSNotFound &&
              [raw rangeOfString:@"<!ENTITY" options:NSCaseInsensitiveSearch]
                      .location == NSNotFound,
          @"FOMOD XML document types and entity declarations are unsupported");
    NSError *xmlError = nil;
    document =
        [[NSXMLDocument alloc] initWithData:data
                                    options:NSXMLNodeLoadExternalEntitiesNever
                                      error:&xmlError];
    check(document != nil,
          xmlError.localizedDescription ?: @"Invalid FOMOD XML");
    auto config = document.rootElement;
    check([config.name isEqual:@"config"], @"Invalid FOMOD root");
    // Reject unknown required behavior before showing choices; never silently
    // skip a script/dependency.
    NSSet *tags = [NSSet setWithArray:@[
      @"config",
      @"moduleName",
      @"moduleImage",
      @"moduleDependencies",
      @"dependencies",
      @"fileDependency",
      @"flagDependency",
      @"requiredInstallFiles",
      @"folder",
      @"file",
      @"installSteps",
      @"installStep",
      @"visible",
      @"optionalFileGroups",
      @"group",
      @"plugins",
      @"plugin",
      @"description",
      @"image",
      @"typeDescriptor",
      @"type",
      @"dependencyType",
      @"defaultType",
      @"patterns",
      @"pattern",
      @"files",
      @"conditionFlags",
      @"flag",
      @"conditionalFileInstalls"
    ]];
    NSMutableArray<NSXMLElement *> *queue =
        [NSMutableArray arrayWithObject:config];
    size_t total = 0;
    while (queue.count) {
      auto e = queue.lastObject;
      [queue removeLastObject];
      check(++total < 20000, @"FOMOD descriptor is too complex");
      check(
          [tags containsObject:e.name],
          [NSString stringWithFormat:@"Unsupported FOMOD element: %@", e.name]);
      for (NSXMLNode *n in e.children)
        if (n.kind == NSXMLElementKind)
          [queue addObject:(NSXMLElement *)n];
    }
    check(dependency(child(config, @"moduleDependencies")),
          @"FOMOD module dependencies are not satisfied");
}

Mapping FomodModel::mapping(NSArray<NSXMLElement*>* steps, NSMutableDictionary<NSNumber*, NSArray<NSXMLElement*>*>* selections)
{
    [flags removeAllObjects];
    for (NSUInteger i = 0; i < steps.count; ++i) {
      if (!dependency(child(steps[i], @"visible"))) {
        [selections removeObjectForKey:@(i)];
        continue;
      }
      for (NSXMLElement *p in selections[@(i)])
        for (NSXMLElement *f in children(child(p, @"conditionFlags"), @"flag"))
          flags[attr(f, @"name")] = f.stringValue ?: @"";
    }
    std::vector<std::tuple<int, std::string, std::string>> items;
    auto config = document.rootElement;
    files(child(config, @"requiredInstallFiles"), items);
    for (NSUInteger i = 0; i < steps.count; ++i) {
      auto step = steps[i];
      if (!dependency(child(step, @"visible")))
        continue;
      for (NSXMLElement *g in children(child(step, @"optionalFileGroups"),
                                       @"group"))
        for (NSXMLElement *p in children(child(g, @"plugins"), @"plugin")) {
          if ([selections[@(i)] containsObject:p])
            files(child(p, @"files"), items);
          else
            for (NSXMLNode *n in child(p, @"files").children)
              if (n.kind == NSXMLElementKind) {
                auto e = (NSXMLElement *)n;
                bool always =
                         [attr(e, @"alwaysInstall", @"false") isEqual:@"true"],
                     usable = [attr(e, @"installIfUsable", @"false")
                                  isEqual:@"true"] &&
                              ![type(p) isEqual:@"NotUsable"];
                if (always || usable) {
                  NSXMLElement *wrapper =
                      [NSXMLElement elementWithName:@"files"];
                  [wrapper addChild:[e copy]];
                  files(wrapper, items);
                }
              }
        }
    }
    for (NSXMLElement *pattern in children(
             child(child(config, @"conditionalFileInstalls"), @"patterns"),
             @"pattern"))
      if (dependency(child(pattern, @"dependencies")))
        files(child(pattern, @"files"), items);
    std::stable_sort(items.begin(), items.end(), [](auto &a, auto &b) {
      return std::get<0>(a) < std::get<0>(b);
    });
    Mapping result;
    std::map<std::string, std::string> spellings;
    for (auto &item : items) {
      auto dest = std::get<1>(item);
      std::string normalized;
      check(xr_mod::safe_package_path(dest, normalized),
            @"Unsafe FOMOD output");
      fs::path output(normalized);
      auto first = output.begin()->string();
      std::string lower = first;
      std::transform(lower.begin(), lower.end(), lower.begin(),
                     [](unsigned char c) { return std::tolower(c); });
      bool is_gamedata_sub = (lower == "configs" || lower == "scripts" || lower == "textures" ||
                              lower == "meshes" || lower == "sounds" || lower == "levels" ||
                              lower == "shaders" || lower == "spawns" || lower == "anims");
      if (is_gamedata_sub) {
        normalized = (fs::path("gamedata") / output).generic_string();
      }
      std::string k = normalized;
      std::transform(k.begin(), k.end(), k.begin(),
                     [](unsigned char c) { return std::tolower(c); });
      auto old = spellings.find(k);
      if (old != spellings.end())
        result.erase(old->second);
      spellings[k] = normalized;
      result[normalized] = std::get<2>(item);
    }
    return result;
}
}

#pragma once
#import <Foundation/Foundation.h>
#include "mod_install.h"
#include <map>
#include <set>
#include <unordered_map>

namespace xr_fomod {
namespace fs = std::filesystem;
using Mapping = std::map<std::string, std::string>;
void check(bool value, NSString* message);
NSString* str(const std::string& value);
NSString* attr(NSXMLElement* element, NSString* key, NSString* fallback = @"");
NSArray<NSXMLElement*>* children(NSXMLElement* element, NSString* name);
NSXMLElement* child(NSXMLElement* element, NSString* name);
NSArray<NSXMLElement*>* ordered(NSXMLElement* element, NSString* name);

struct FomodModel {
    fs::path stage, root;
    std::unordered_map<std::string, std::unordered_map<std::string, fs::path>> dirCache;
    NSXMLDocument* document;
    NSMutableDictionary<NSString*, NSString*>* flags = [NSMutableDictionary new];
    std::function<int(const std::string&)> active;
    fs::path resolve(const fs::path& rel);
    bool dependency(NSXMLElement* element);
    NSString* type(NSXMLElement* plugin);
    void files(NSXMLElement* list, std::vector<std::tuple<int, std::string, std::string>>& items);
    void load(const xr_mod::Layout& layout);
    Mapping mapping(NSArray<NSXMLElement*>* steps, NSMutableDictionary<NSNumber*, NSArray<NSXMLElement*>*>* selections);
};
}

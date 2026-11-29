#pragma once
#include <string>
#include <vector>
namespace xr_shader_cache {
struct Target { std::string path; bool database_only = false; };
std::vector<Target> targets(const std::string& game, const std::string& fsgame,
    const std::string& user_cache, const std::string& executable,
    const std::string& override_path, std::string& error);
// Missing entries succeed; symlinks and unrelated database-directory entries are preserved.
bool clear(const std::vector<Target>&, std::string& result);
void installation(int argc, char** argv);
// Called before platform/AppKit initialization. Helper mode returns >= 0; ordinary launch -1.
int startup(int argc, char** argv);
}
#ifdef __OBJC__
#import <Foundation/Foundation.h>
NSArray<NSDictionary*>* xr_shader_cache_locations(NSString* overridePath, NSString** error);
bool xr_shader_cache_restart(NSArray<NSDictionary*>* locations, NSString** error);
#endif

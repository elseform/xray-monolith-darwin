#pragma once
#include "mod_install.h"
#import <Cocoa/Cocoa.h>
#include <memory>
// Chooses package content without writing any installation/profile data.
// Returns an empty mapping on cancellation/error. UI is main-thread only.
std::map<std::string, std::string>
xr_choose_mod_content(const std::filesystem::path &stage,
                      const xr_mod::Layout &layout,
                      const std::function<int(const std::string &)> &activeFile,
                      std::string &error,
                      const std::function<NSInteger(NSAlert *)> &present = {});

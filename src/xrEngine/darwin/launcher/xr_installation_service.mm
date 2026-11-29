#include "xr_launcher_services.h"
#include "xr_engine_data.h"
#include "mo2_profile_document.h"
#include "../../../xrCore/darwin/mo2_import.h"
#import <CommonCrypto/CommonDigest.h>
#include <unistd.h>
#include <sys/stat.h>

NSString* InstallationService::working_directory()
{
    return NSFileManager.defaultManager.currentDirectoryPath;
}

NSString* InstallationService::runner_appdata_path(NSString* name)
{
    return [[InstallationService::working_directory() stringByAppendingPathComponent:@"appdata"] stringByAppendingPathComponent:name];
}

bool InstallationService::running_as_bundle()
{
    return [NSBundle.mainBundle.bundleURL.pathExtension isEqualToString:@"app"];
}

NSString* InstallationService::create_mod_library_directory(NSString* path)
{
    if (![path isKindOfClass:NSString.class] || !path.isAbsolutePath)
        return @"Choose an absolute location for the new modpack.";
    NSFileManager* files = NSFileManager.defaultManager;
    BOOL directory = NO;
    if ([files fileExistsAtPath:path isDirectory:&directory])
        return directory
            ? @"A folder already exists there. Use Select… to choose it."
            : @"A file already exists there. Choose another name or location.";
    NSString* parent = path.stringByDeletingLastPathComponent;
    if (![files fileExistsAtPath:parent isDirectory:&directory] || !directory)
        return @"The parent folder does not exist. Choose another location.";
    NSError* error = nil;
    if (![files createDirectoryAtPath:path withIntermediateDirectories:NO attributes:nil error:&error])
        return error.localizedDescription ?: @"The new modpack folder could not be created.";
    return @"";
}

NSSavePanel* xr_new_mod_library_panel()
{
    NSSavePanel* picker = NSSavePanel.savePanel;
    picker.canCreateDirectories = YES;
    picker.nameFieldStringValue = @"new-modpack";
    picker.prompt = @"Create Modpack";
    picker.title = @"Create New Modpack";
    picker.message = @"Choose where to create the native mod library. The launcher will add downloads, mods, overwrite and profiles inside it.";
    return picker;
}

bool InstallationService::valid_fsgame(NSString* path)
{
    if (![path isKindOfClass:NSString.class] || !path.isAbsolutePath ||
        ![path.lastPathComponent isEqualToString:@"fsgame.ltx"])
        return false;
    BOOL directory = NO;
    NSFileManager* files = NSFileManager.defaultManager;
    return [files fileExistsAtPath:path isDirectory:&directory] && !directory &&
        [files isReadableFileAtPath:path];
}

bool InstallationService::has_directory(NSString* folder, NSString* name)
{
    BOOL directory = NO;
    return [NSFileManager.defaultManager
        fileExistsAtPath:[folder stringByAppendingPathComponent:name] isDirectory:&directory] && directory;
}

// A game installation has a gamedata folder next to its fsgame.ltx.
bool InstallationService::valid_installation(NSString* fsgame)
{
    NSString* base = fsgame.stringByDeletingLastPathComponent;
    return InstallationService::has_directory(base, @"gamedata") &&
        access(base.fileSystemRepresentation, R_OK | X_OK) == 0 &&
        access([base stringByAppendingPathComponent:@"gamedata"].fileSystemRepresentation, R_OK | X_OK) == 0;
}


NSString* InstallationService::build_manifest_path()
{
    if (running_as_bundle())
        return [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"BUILD-MANIFEST.json"];
    return [NSBundle.mainBundle.executablePath.stringByDeletingLastPathComponent
        stringByAppendingPathComponent:@"BUILD-MANIFEST.json"];
}

namespace
{
bool readable_file(NSString* path)
{
    BOOL directory = NO;
    return [NSFileManager.defaultManager fileExistsAtPath:path isDirectory:&directory] && !directory &&
        [NSFileManager.defaultManager isReadableFileAtPath:path];
}

bool same_directory(NSString* a, NSString* b)
{
    struct stat left{}, right{};
    return stat(a.fileSystemRepresentation, &left) == 0 && stat(b.fileSystemRepresentation, &right) == 0 &&
        left.st_dev == right.st_dev && left.st_ino == right.st_ino;
}

bool writable_directory(NSString* path)
{
    NSFileManager* files = NSFileManager.defaultManager;
    BOOL directory = NO;
    if ([files fileExistsAtPath:path isDirectory:&directory])
    {
        if (!directory) return false;
    }
    else
    {
        // Do not create appdata merely by inspecting a candidate installation.
        path = path.stringByDeletingLastPathComponent;
        if (![files fileExistsAtPath:path isDirectory:&directory] || !directory) return false;
    }
    if (access(path.fileSystemRepresentation, R_OK | W_OK | X_OK) != 0) return false;
    NSMutableData* pattern = [[[path stringByAppendingPathComponent:@".anomaly-preflight.XXXXXX"]
        dataUsingEncoding:NSUTF8StringEncoding] mutableCopy];
    [pattern appendBytes:"" length:1];
    char* name = static_cast<char*>(pattern.mutableBytes);
    const int file = mkstemp(name);
    if (file < 0) return false;
    const bool written = write(file, "ok", 2) == 2;
    const bool closed = close(file) == 0;
    const bool removed = unlink(name) == 0;
    return written && closed && removed;
}
}

NSDictionary<NSString*, NSString*>* InstallationService::preflight(NSString* fsgame, NSString* mo2,
    NSString* profile, NSString* manifestPath, bool requireMods, bool allowLibraryInitialization)
{
    NSMutableDictionary* failures = [NSMutableDictionary new];
    NSString* base = fsgame.stringByDeletingLastPathComponent;
    NSFileManager* files = NSFileManager.defaultManager;
    if (!valid_fsgame(fsgame) || !valid_installation(fsgame))
    {
        failures[@"base"] = @"Base game files are missing or unreadable. Choose the Anomaly folder containing readable fsgame.ltx and gamedata, or restore them from your Anomaly download.";
        return failures;
    }
    else
    {
        // These archives belong to the base game, not to MO2 or the engine DB.
        for (NSString* relative in @[@"db/files.db0", @"db/shaders.db0", @"db/configs/configs.db0", @"db/configs/scripts.db0"])
            if (!readable_file([base stringByAppendingPathComponent:relative]))
            {
                failures[@"base"] = [NSString stringWithFormat:@"Required base file is missing or unreadable: %@. Restore the base game's db folder from your Anomaly download, or choose a complete installation.", relative];
                break;
            }
    }
    if (!failures[@"base"])
    {
        NSString* text = [NSString stringWithContentsOfFile:fsgame encoding:NSISOLatin1StringEncoding error:nil];
        NSMutableDictionary* aliases = [@{@"$fs_root$": base} mutableCopy];
        for (NSString* line in [text componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet])
        {
            NSString* content = [line componentsSeparatedByString:@";"].firstObject;
            NSArray* assignment = [content componentsSeparatedByString:@"="];
            if (assignment.count != 2) continue;
            NSString* key = [assignment[0] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
            NSArray* parts = [assignment[1] componentsSeparatedByString:@"|"];
            if (parts.count < 3) continue;
            NSString* root = [parts[2] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
            NSString* add = parts.count > 3 ? [parts[3] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet] : @"";
            add = [add stringByReplacingOccurrencesOfString:@"\\" withString:@"/"];
            NSString* resolved = aliases[root] ?: (root.isAbsolutePath ? root : [base stringByAppendingPathComponent:root]);
            if (aliases[key]) continue;
            aliases[key] = [resolved stringByAppendingPathComponent:add].stringByStandardizingPath;
        }
        for (NSArray* required in @[@[@"$app_data_root$", @"appdata"], @[@"$game_data$", @"gamedata"], @[@"$arch_dir_resource$", @"db/mods"]])
            if (![aliases[required[0]] isEqual:[base stringByAppendingPathComponent:required[1]].stringByStandardizingPath])
            {
                failures[@"base"] = [NSString stringWithFormat:@"fsgame.ltx does not map %@ to %@. Restore the standard Anomaly fsgame.ltx for this installation before continuing.", required[0], required[1]];
                break;
            }
    }
    if (mo2.length)
    {
        xr_mod::MO2Installation installation;
        xr_mod::ModList list;
        std::string error;
        std::string requestedProfile = profile.UTF8String ?: "";
        try
        {
            if (!xr_mod::read_mo2_installation(mo2.fileSystemRepresentation, installation, error))
            {
                bool pending = false; std::string initial;
                if (!allowLibraryInitialization ||
                    !xr_mod::inspect_mod_library(mo2.fileSystemRepresentation, pending, initial, error) || !pending)
                    failures[@"mo2"] = [NSString stringWithFormat:@"The mod library could not be read: %s. Choose a native mod library or repair the existing MO2 installation.", error.c_str()];
            }
            else if (installation.organizer_ini && installation.game_directory.empty())
                failures[@"mo2"] = @"The MO2 installation's game directory cannot be verified. Set gamePath in ModOrganizer.ini to the selected Anomaly folder (Wine Z: path), then choose the mod library again.";
            else if (installation.organizer_ini && !same_directory(@(installation.game_directory.c_str()), base))
                failures[@"mo2"] = [NSString stringWithFormat:@"The MO2 installation targets %@, which does not match the selected base %@. Use Pick installation to select a matching base and mod library together, or clear the mod library in setup.", @(installation.game_directory.c_str()), base];
            else if (requireMods && !(allowLibraryInitialization && installation.profiles.empty()) &&
                     !xr_mod::read_mo2_modlist(installation,
                         requestedProfile.empty() && allowLibraryInitialization && !installation.profiles.empty()
                             ? installation.profiles.front() : requestedProfile,
                         list, error))
                failures[@"mo2"] = [NSString stringWithFormat:@"The profile cannot be used: %s. Restore missing enabled mods or choose a valid profile on the Mods page.", error.c_str()];
        }
        catch (const std::exception& error)
        {
            failures[@"mo2"] = [NSString stringWithFormat:@"The mod library could not be inspected: %s. Repair its folders or choose another mod library.", error.what()];
        }
    }
    else if (profile.length)
        failures[@"mo2"] = @"A profile is selected without a mod library. Choose a mod library, or clear the profile to play Anomaly alone.";

    if (!failures[@"base"] && !writable_directory([base stringByAppendingPathComponent:@"appdata"]))
        failures[@"appdata"] = [NSString stringWithFormat:@"Appdata is not writable: %@. Give your account read/write access, free disk space, or move the installation to a writable folder; appdata must be a folder.", [base stringByAppendingPathComponent:@"appdata"]];

    NSString* issue = EngineDataService::issue(fsgame, manifestPath);
    if (issue) failures[@"db"] = issue;
    return failures;
}

NSString* InstallationService::preflight_message(NSDictionary<NSString*, NSString*>* failures)
{
    NSMutableArray* messages = [NSMutableArray new];
    for (NSString* key in @[@"base", @"mo2", @"appdata", @"db"])
        if (failures[key]) [messages addObject:failures[key]];
    return [messages componentsJoinedByString:@"\n\n"];
}

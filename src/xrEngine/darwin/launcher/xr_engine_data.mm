#include "xr_engine_data.h"
#include "xr_launcher_services.h"
#import <CommonCrypto/CommonDigest.h>
#include <atomic>
#include <filesystem>
#include <stdexcept>
#include <memory>
#include <sys/file.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

namespace
{
namespace fs = std::filesystem;
NSArray<NSString*>* target_roots(bool allGamedata)
{
    return allGamedata ? @[@"gamedata", @"db/mods"] :
        @[@"gamedata/configs", @"gamedata/materials", @"gamedata/scripts", @"gamedata/shaders", @"db/mods"];
}
NSString* str(const fs::path& path) { return @(path.c_str()); }
fs::path path(NSString* value) { return fs::path(value.fileSystemRepresentation); }
void fail(NSString* message) { throw std::runtime_error(message.UTF8String); }
void require(bool ok, NSString* message) { if (!ok) fail(message); }
bool kept(NSString* relative)
{
    return [@[@"gamedata/configs/localization.ltx", @"gamedata/configs/axr_options.ltx", @"gamedata/configs/cache_dbg.ltx"] containsObject:relative];
}
bool is_first_installation(NSDictionary* before, NSDictionary* volumes)
{
    for (NSString* key in before)
    {
        if ([key hasPrefix:@"db/mods/00_modded_exes_gamedata"]) return false;
    }
    if ([volumes isKindOfClass:NSDictionary.class])
    {
        for (NSString* volume in volumes)
        {
            if (before[[@"db/mods" stringByAppendingPathComponent:volume]]) return false;
        }
    }
    return true;
}
NSString* hash_file(const fs::path& file)
{
    int fd = open(file.c_str(), O_RDONLY | O_NOFOLLOW);
    require(fd >= 0, [@"Cannot read " stringByAppendingString:str(file)]);
    struct stat info{};
    if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode)) { close(fd); fail(@"Expected a regular file."); }
    CC_SHA256_CTX context; CC_SHA256_Init(&context);
    unsigned char bytes[65536], result[CC_SHA256_DIGEST_LENGTH];
    ssize_t count;
    while ((count = read(fd, bytes, sizeof(bytes))) > 0) CC_SHA256_Update(&context, bytes, (CC_LONG)count);
    const int closed = close(fd);
    require(count == 0 && closed == 0, @"File hashing failed.");
    CC_SHA256_Final(result, &context);
    NSMutableString* value = [NSMutableString new];
    for (unsigned char byte : result) [value appendFormat:@"%02x", byte];
    return value;
}
void sync_directory(const fs::path& directory)
{
    int fd = open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    require(fd >= 0, @"Cannot open directory for synchronization.");
    const bool ok = fsync(fd) == 0; close(fd);
    require(ok, @"Cannot sync installation directory.");
}
void safe_directory(const fs::path& directory, bool create = false)
{
    fs::path current;
    for (const auto& component : directory)
    {
        current /= component;
        auto status = fs::symlink_status(current);
        if (status.type() == fs::file_type::not_found && create)
        {
            fs::create_directory(current); sync_directory(current.parent_path()); sync_directory(current);
            status = fs::symlink_status(current);
        }
        require(fs::is_directory(status) && !fs::is_symlink(status), [@"Expected a real directory: " stringByAppendingString:str(current)]);
    }
}
fs::path base_path(NSString* fsgame)
{
    require(fsgame.isAbsolutePath && [fsgame.lastPathComponent isEqual:@"fsgame.ltx"], @"Choose an Anomaly installation first.");
    // Resolve the selected root once. Descendants are never followed through symlinks.
    fs::path base = fs::canonical(path(fsgame.stringByDeletingLastPathComponent));
    safe_directory(base / "gamedata"); safe_directory(base / "db");
    return base;
}
void snapshot_entry(const fs::path& base, const fs::path& file, NSMutableDictionary* result)
{
    const auto status = fs::symlink_status(file);
    require(fs::is_regular_file(status) || fs::is_directory(status), [@"Unsupported file or symbolic link: " stringByAppendingString:str(file)]);
    NSString* relative = str(file.lexically_relative(base));
    result[relative] = fs::is_directory(status) ? @{@"kind": @"directory", @"mode": @((unsigned)status.permissions())} :
        @{@"kind": @"file", @"mode": @((unsigned)status.permissions()), @"sha256": hash_file(file)};
    if (fs::is_directory(status))
        for (const auto& child : fs::directory_iterator(file)) snapshot_entry(base, child.path(), result);
}
NSDictionary* snapshot(const fs::path& base, bool allGamedata = false)
{
    NSMutableDictionary* result = [NSMutableDictionary new];
    for (NSString* root in target_roots(allGamedata))
    {
        const auto file = base / path(root);
        if (fs::symlink_status(file.parent_path()).type() != fs::file_type::not_found) safe_directory(file.parent_path());
        if (fs::symlink_status(file).type() != fs::file_type::not_found) snapshot_entry(base, file, result);
    }
    return result;
}
NSDictionary* read_json(const fs::path& file)
{
    NSData* data = [NSData dataWithContentsOfFile:str(file)];
    id value = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
    require([value isKindOfClass:NSDictionary.class], [@"Invalid manifest: " stringByAppendingString:str(file)]);
    return value;
}
void durable_json(NSDictionary* value, const fs::path& file)
{
    NSError* error = nil;
    NSData* data = [NSJSONSerialization dataWithJSONObject:value options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys error:&error];
    require(data && [data writeToFile:str(file) options:NSDataWritingAtomic error:&error], error.localizedDescription ?: @"Cannot write transaction manifest.");
    int fd = open(file.c_str(), O_RDONLY | O_NOFOLLOW);
    require(fd >= 0, @"Cannot sync transaction manifest.");
    const bool ok = fsync(fd) == 0; close(fd);
    int parent = open(file.parent_path().c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    const bool parentOK = parent >= 0 && fsync(parent) == 0;
    if (parent >= 0) close(parent);
    require(ok && parentOK, @"Cannot sync transaction manifest.");
}
void copy_verified_file(const fs::path& from, const fs::path& to)
{
    safe_directory(to.parent_path(), true);
    require(fs::is_regular_file(fs::symlink_status(from)), @"Backup source is not a regular file.");
    require(fs::symlink_status(to).type() == fs::file_type::not_found, @"Copy destination already exists.");
    NSError* error = nil;
    require([NSFileManager.defaultManager copyItemAtPath:str(from) toPath:str(to) error:&error], error.localizedDescription ?: @"File copy failed.");
    int fd = open(to.c_str(), O_RDONLY | O_NOFOLLOW);
    require(fd >= 0, @"Cannot sync copied file.");
    const bool ok = fsync(fd) == 0; close(fd);
    require(ok, @"Cannot sync copied file.");
    sync_directory(to.parent_path());
}
NSDictionary* payload(NSString* manifestPath)
{
    fs::path manifest = path(manifestPath ?: InstallationService::build_manifest_path());
    manifest = fs::canonical(manifest.parent_path()) / manifest.filename();
    safe_directory(manifest.parent_path());
    require(fs::is_regular_file(fs::symlink_status(manifest)), @"The app's build manifest is missing or unsafe. Reinstall the app.");
    NSDictionary* value = read_json(manifest);
    id db = value[@"engine_db"];
    id volumes = [db isKindOfClass:NSDictionary.class] ? db[@"volumes"] : nil;
    require([volumes isKindOfClass:NSDictionary.class] && [volumes count], @"The app has no valid engine DB manifest. Reinstall the app.");
    fs::path directory = manifest.parent_path() / "EngineDB";
    safe_directory(directory);
    NSMutableSet* names = [NSMutableSet new];
    for (NSUInteger i = 0; i < [volumes count]; ++i)
    {
        NSString* name = [NSString stringWithFormat:@"00_modded_exes_gamedata.db%lu", (unsigned long)i];
        id hash = volumes[name];
        require([hash isKindOfClass:NSString.class] && [hash length] == 64 &&
            [hash rangeOfString:@"^[0-9a-f]{64}$" options:NSRegularExpressionSearch].location != NSNotFound, @"Invalid engine DB volume manifest. Reinstall the app.");
        require([hash_file(directory / path(name)) isEqual:hash], @"Bundled engine DB is corrupt. Reinstall the app.");
        [names addObject:name];
    }
    NSMutableSet* actual = [NSMutableSet new];
    for (const auto& entry : fs::directory_iterator(directory)) [actual addObject:str(entry.path().filename())];
    require([actual isEqual:names], @"Bundled engine DB has unexpected files. Reinstall the app.");
    return @{@"volumes": volumes, @"directory": str(directory), @"engine": value[@"engine"] ?: @{}};
}
bool ready(NSDictionary* state, NSDictionary* volumes)
{
    NSMutableDictionary* actual = [NSMutableDictionary new];
    for (NSString* name in state)
    {
        NSDictionary* entry = state[name];
        if (kept(name)) continue;
        if ([name isEqual:@"gamedata"] || [name isEqual:@"gamedata/configs"] || [name isEqual:@"db/mods"]) continue;
        if ([name hasPrefix:@"db/mods/"] && [entry[@"kind"] isEqual:@"file"])
            actual[name.lastPathComponent] = entry[@"sha256"];
        else return false;
    }
    return [actual isEqual:volumes];
}
struct Lock
{
    int fd = -1;
    explicit Lock(const fs::path& base)
    {
        safe_directory(base / ".darwin-backups", true);
        fd = open((base / ".darwin-backups/.install.lock").c_str(), O_RDWR | O_CREAT | O_NOFOLLOW, 0600);
        if (fd < 0) fail(@"Cannot create the installation lock.");
        if (flock(fd, LOCK_EX | LOCK_NB) != 0) { close(fd); fd = -1; fail(@"Another engine-data installer is using this installation."); }
    }
    ~Lock() { if (fd >= 0) { flock(fd, LOCK_UN); close(fd); } }
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
};
NSArray* pending(const fs::path& base)
{
    const auto directory = base / ".darwin-backups";
    if (fs::symlink_status(directory).type() == fs::file_type::not_found) return @[];
    safe_directory(directory);
    NSMutableArray* result = [NSMutableArray new];
    for (const auto& entry : fs::directory_iterator(directory))
    {
        if (entry.path().filename() == ".install.lock" || entry.path().filename() == ".DS_Store") continue;
        require(fs::is_directory(entry.symlink_status()), @"Unsafe entry in .darwin-backups. Inspect the backup folder.");
        const auto file = entry.path() / "manifest.json";
        if (fs::symlink_status(file).type() == fs::file_type::not_found) continue; // An interrupted backup before journaling never mutated the game.
        require(fs::is_regular_file(fs::symlink_status(file)), @"Unsafe backup manifest.");
        NSDictionary* journal = read_json(file);
        NSString* state = journal[@"state"];
        require([state isKindOfClass:NSString.class], @"Backup journal has no transaction state.");
        if ([state isEqual:@"installing"] || [state isEqual:@"recovering"]) [result addObject:str(entry.path())];
        else require([@[@"backing-up", @"prepared", @"complete", @"rolled-back"] containsObject:state], @"Unknown backup transaction state.");
    }
    return result;
}
void clear_configs(const fs::path& base, const fs::path& directory)
{
    for (const auto& entry : fs::directory_iterator(directory))
        if (!kept(str(entry.path().lexically_relative(base)))) fs::remove_all(entry.path());
    sync_directory(directory);
}
void clear_targets(const fs::path& base, bool preserve, bool allGamedata)
{
    // Validate the entire target set before removing any member.
    snapshot(base, allGamedata);
    for (NSString* root in target_roots(allGamedata))
    {
        const auto target = base / path(root);
        if (!fs::exists(target)) continue;
        if (preserve && [root isEqual:@"gamedata/configs"])
        {
            clear_configs(base, target);
        }
        else if (preserve && [root isEqual:@"gamedata"])
        {
            for (const auto& entry : fs::directory_iterator(target))
            {
                if (entry.path().filename() == "configs" && fs::is_directory(entry.symlink_status()))
                    clear_configs(base, entry.path());
                else fs::remove_all(entry.path());
            }
            sync_directory(target);
        }
        else fs::remove_all(target);
        if (!preserve || (![root isEqual:@"gamedata/configs"] && ![root isEqual:@"gamedata"]))
            sync_directory(target.parent_path());
    }
}
void verify_backup(const fs::path& backup, NSDictionary* original, bool allGamedata)
{
    require([original isKindOfClass:NSDictionary.class], @"Backup inventory is invalid.");
    for (NSString* relative in original)
    {
        require([relative isKindOfClass:NSString.class] && !relative.isAbsolutePath, @"Unsafe backup inventory path.");
        const auto item = path(relative);
        require(item.lexically_normal() == item, @"Unsafe backup inventory path.");
        bool allowed = false;
        for (NSString* root in target_roots(allGamedata))
            if ([relative isEqual:root] || [relative hasPrefix:[root stringByAppendingString:@"/"]]) allowed = true;
        require(allowed, @"Backup inventory escapes installation targets.");
        id entry = original[relative];
        require([entry isKindOfClass:NSDictionary.class] && [entry[@"mode"] isKindOfClass:NSNumber.class], @"Invalid backup entry.");
    }
    require([snapshot(backup, allGamedata) isEqual:original], @"Backup verification failed; the installation was not changed. Inspect the backup folder.");
}
void restore(const fs::path& base, const fs::path& backup)
{
    safe_directory(backup);
    NSMutableDictionary* journal = [read_json(backup / "manifest.json") mutableCopy];
    require([journal[@"installation"] isEqual:str(base)] && [journal[@"schema"] isEqual:@1], @"Backup belongs to a different installation or format.");
    // Older schema-1 journals covered only the engine folders and have no scope flag.
    id scope = journal[@"all_gamedata"];
    require(!scope || ([scope isKindOfClass:NSNumber.class] && ([scope isEqual:@NO] || [scope isEqual:@YES])),
        @"Invalid backup transaction scope.");
    const bool allGamedata = [scope boolValue];
    NSDictionary* original = journal[@"original"];
    verify_backup(backup, original, allGamedata);
    journal[@"state"] = @"recovering"; durable_json(journal, backup / "manifest.json");
    clear_targets(base, false, allGamedata);
    // Parent directories before children; file permissions after writing.
    NSArray* names = [[original allKeys] sortedArrayUsingSelector:@selector(compare:)];
    for (NSString* relative in names)
    {
        NSDictionary* entry = original[relative];
        const auto destination = base / path(relative);
        if ([entry[@"kind"] isEqual:@"directory"]) safe_directory(destination, true);
        else copy_verified_file(backup / path(relative), destination);
    }
    for (NSString* relative in names.reverseObjectEnumerator)
        fs::permissions(base / path(relative), (fs::perms)[original[relative][@"mode"] unsignedIntValue]);
    require([snapshot(base, allGamedata) isEqual:original], @"Rollback verification failed. Restore the recorded backup manually.");
    journal[@"state"] = @"rolled-back"; durable_json(journal, backup / "manifest.json");
}
NSDictionary* error_result(const std::exception& error, NSString* backup = nil)
{
    NSString* message = @(error.what());
    if (backup.length)
    {
        message = [message stringByAppendingFormat:@"\n\nBackup: %@", backup];
        std::error_code ec;
        if (fs::exists(path(backup), ec))
            return @{@"error": message, @"backup": backup};
    }
    return @{@"error": message};
}
}

NSString* EngineDataService::issue(NSString* fsgame, NSString* manifestPath)
{
    try
    {
        const auto base = base_path(fsgame);
        if (pending(base).count) return @"An earlier preparation was interrupted. Prepare the installation to recover it.";
        NSDictionary* db = payload(manifestPath);
        return ready(snapshot(base), db[@"volumes"]) ? nil : @"Prepare this installation for the current build.";
    }
    catch (const std::exception& error) { return @(error.what()); }
}
bool EngineDataService::has_pending_recovery(NSString* fsgame)
{
    try { return pending(base_path(fsgame)).count > 0; }
    catch (...) { return false; }
}
bool EngineDataService::is_first_install(NSString* fsgame, NSString* manifestPath)
{
    try
    {
        const auto base = base_path(fsgame);
        NSDictionary* db = payload(manifestPath);
        return is_first_installation(snapshot(base), db[@"volumes"]);
    }
    catch (...) { return true; }
}
NSString* EngineDataService::backup_path(NSString* fsgame)
{
    NSDateFormatter* format = [NSDateFormatter new]; format.dateFormat = @"yyyy-MM-dd_HHmmss";
    return [[str(base_path(fsgame)) stringByAppendingPathComponent:@".darwin-backups"]
        stringByAppendingPathComponent:[NSString stringWithFormat:@"%@-%@", [format stringFromDate:NSDate.date], NSUUID.UUID.UUIDString.lowercaseString]];
}
NSDictionary* EngineDataService::recover(NSString* fsgame)
{
    try
    {
        const auto base = base_path(fsgame); Lock lock(base);
        for (NSString* backup in pending(base))
        {
            try { restore(base, path(backup)); }
            catch (const std::exception& error) { return error_result(error, backup); }
        }
        return @{};
    }
    catch (const std::exception& error) { return error_result(error); }
}
NSDictionary* EngineDataService::install(NSString* fsgame, NSString* backupName, NSString* manifestPath,
    void (^progress)(NSString*), void (^checkpoint)(NSString*))
{
    bool mutating = false;
    std::unique_ptr<Lock> lock;
    fs::path installBase;
    try
    {
        const auto base = base_path(fsgame); installBase = base;
        lock = std::make_unique<Lock>(base);
        require(pending(base).count == 0, @"Recover the interrupted installation first.");
        auto failures = InstallationService::preflight(fsgame, @"", @"", manifestPath ?: InstallationService::build_manifest_path(), false);
        for (NSString* key in failures) if (![key isEqual:@"db"]) fail(failures[key]);
        if (progress) progress(@"Verifying bundled engine data…");
        NSDictionary* db = payload(manifestPath);
        NSDictionary* engineState = snapshot(base);
        if (ready(engineState, db[@"volumes"])) return @{@"unchanged": @YES};
        const bool firstInstall = is_first_installation(engineState, db[@"volumes"]);
        NSDictionary* before = firstInstall ? snapshot(base, true) : engineState;
        const auto backup = path(backupName);
        require(backup.parent_path() == base / ".darwin-backups" && !fs::exists(backup) &&
            fs::symlink_status(backup).type() == fs::file_type::not_found, @"Invalid or existing backup destination.");
        safe_directory(backup, true);
        NSMutableDictionary* journal = [@{@"schema": @1, @"installation": str(base), @"engine": db[@"engine"],
            @"original": before, @"all_gamedata": @(firstInstall), @"state": @"backing-up"} mutableCopy];
        durable_json(journal, backup / "manifest.json");
        if (progress) progress(@"Backing up installation files…");
        NSArray* names = [[before allKeys] sortedArrayUsingSelector:@selector(compare:)];
        for (NSString* relative in names)
        {
            if ([before[relative][@"kind"] isEqual:@"directory"]) safe_directory(backup / path(relative), true);
            else copy_verified_file(base / path(relative), backup / path(relative));
        }
        for (NSString* relative in names.reverseObjectEnumerator)
            fs::permissions(backup / path(relative), (fs::perms)[before[relative][@"mode"] unsignedIntValue]);
        verify_backup(backup, before, firstInstall);
        const auto stage = backup / "replacement"; safe_directory(stage, true);
        for (NSString* name in db[@"volumes"])
        {
            copy_verified_file(path(db[@"directory"]) / path(name), stage / path(name));
            require([hash_file(stage / path(name)) isEqual:db[@"volumes"][name]], @"Replacement DB verification failed.");
        }
        journal[@"state"] = @"prepared"; durable_json(journal, backup / "manifest.json");
        if (checkpoint) checkpoint(@"prepared");
        require([snapshot(base, firstInstall) isEqual:before], @"Installation files changed while backing up. Retry after other tools finish.");
        journal[@"state"] = @"installing"; durable_json(journal, backup / "manifest.json"); mutating = true;
        if (progress) progress(@"Installing engine data…");
        clear_targets(base, true, firstInstall);
        if (checkpoint) checkpoint(@"cleared");
        safe_directory(base / "gamedata/configs", true); safe_directory(base / "db/mods", true);
        for (NSString* name in db[@"volumes"]) copy_verified_file(stage / path(name), base / "db/mods" / path(name));
        if (checkpoint) checkpoint(@"installed");
        NSDictionary* after = snapshot(base, firstInstall);
        require(ready(after, db[@"volumes"]), @"Installed engine DB verification failed.");
        for (NSString* name in before) if (kept(name))
            require([after[name] isEqual:before[name]], @"A preserved configuration changed during installation.");
        journal[@"state"] = @"complete"; durable_json(journal, backup / "manifest.json");
        return @{@"backup": backupName};
    }
    catch (const std::exception& error)
    {
        // Retain the same lock through rollback; no second installer can enter the gap.
        if (mutating)
        {
            try { restore(installBase, path(backupName)); }
            catch (const std::exception& recovery) {
                return @{@"error": [NSString stringWithFormat:@"%s\nRecovery failed: %s\nBackup: %@", error.what(), recovery.what(), backupName]};
            }
        }
        return error_result(error, backupName);
    }
}

NSDictionary* EngineDataService::prepare_inline(NSString* fsgame, NSString* manifestPath, void (^progress)(NSString*))
{
    try
    {
        const auto base = base_path(fsgame);
        if (pending(base).count)
        {
            if (progress) progress(@"Recovering interrupted installation…");
            NSDictionary* recovery = recover(fsgame);
            if (recovery[@"error"]) return recovery;
        }
        if (progress) progress(@"Checking installation…");
        NSDictionary* failures = InstallationService::preflight(fsgame, @"", @"", manifestPath, false);
        if (!failures.count) return @{@"unchanged": @YES};
        for (NSString* key in failures)
            if (![key isEqual:@"db"]) return @{@"error": failures[key]};
        NSString* backup = backup_path(fsgame);
        NSDictionary* result = install(fsgame, backup, manifestPath, progress);
        if (result[@"error"]) return result;
        NSDictionary* after = InstallationService::preflight(fsgame, @"", @"", manifestPath, false);
        if (after.count) return @{@"error": InstallationService::preflight_message(after)};
        return result;
    }
    catch (const std::exception& error) { return error_result(error); }
}

NSDictionary* xr_installation_work(NSString* title, NSDictionary* (^work)(void (^report)(NSString*)))
{
    if (!NSThread.isMainThread || !NSApp) return work(^(NSString*) {});
    struct WorkState
    {
        std::atomic<bool> done{false};
        NSDictionary* result = nil;
        NSString* latestStatus = nil;
        NSPanel* panel = nil;
        NSWindow* host = nil;
        NSTextField* statusLabel = nil;
        bool modal = false;
    };
    auto state = std::make_shared<WorkState>();
    dispatch_semaphore_t signal = dispatch_semaphore_create(0);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            NSDictionary* value = work(^(NSString* message) {
                NSString* copy = [message copy];
                dispatch_async(dispatch_get_main_queue(), ^{
                    state->latestStatus = copy;
                    if (state->statusLabel) state->statusLabel.stringValue = copy ?: @"";
                });
            });
            state->result = value;
            state->done.store(true, std::memory_order_release);
            dispatch_semaphore_signal(signal);
            dispatch_async(dispatch_get_main_queue(), ^{
                if (state->host && state->panel)
                {
                    NSWindow* host = state->host;
                    NSPanel* panel = state->panel;
                    state->host = nil;
                    state->panel = nil;
                    [host endSheet:panel];
                    [panel orderOut:nil];
                    [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined
                        location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0
                        context:nil subtype:0 data1:0 data2:0] atStart:YES];
                }
                else if (state->modal)
                {
                    state->modal = false;
                    [NSApp stopModalWithCode:NSModalResponseOK];
                    [state->panel orderOut:nil];
                }
            });
        }
    });
    // Fast checks (<200 ms) finish silently without flashing any modal UI.
    if (dispatch_semaphore_wait(signal, dispatch_time(DISPATCH_TIME_NOW, 200 * NSEC_PER_MSEC)) == 0)
        return state->result;

    NSPanel* panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 380, 108)
        styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    panel.releasedWhenClosed = NO;
    [panel standardWindowButton:NSWindowCloseButton].enabled = NO;
    [panel standardWindowButton:NSWindowMiniaturizeButton].enabled = NO;
    [panel standardWindowButton:NSWindowZoomButton].enabled = NO;

    NSTextField* heading = [NSTextField labelWithString:title ?: @"Working…"];
    heading.font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
    NSTextField* status = [NSTextField labelWithString:state->latestStatus ?: @""];
    status.font = [NSFont systemFontOfSize:12];
    status.textColor = NSColor.secondaryLabelColor;
    status.lineBreakMode = NSLineBreakByTruncatingTail;
    NSProgressIndicator* bar = [NSProgressIndicator new];
    bar.style = NSProgressIndicatorStyleBar;
    bar.indeterminate = YES;
    [bar startAnimation:nil];

    NSStackView* stack = [NSStackView stackViewWithViews:@[heading, bar, status]];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeLeading;
    stack.spacing = 8;
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    NSView* content = panel.contentView;
    [content addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [stack.leadingAnchor constraintEqualToAnchor:content.leadingAnchor constant:20],
        [stack.trailingAnchor constraintEqualToAnchor:content.trailingAnchor constant:-20],
        [stack.topAnchor constraintEqualToAnchor:content.topAnchor constant:18],
        [stack.bottomAnchor constraintEqualToAnchor:content.bottomAnchor constant:-18],
        [bar.widthAnchor constraintEqualToAnchor:stack.widthAnchor],
        [status.widthAnchor constraintEqualToAnchor:stack.widthAnchor],
    ]];
    [content layoutSubtreeIfNeeded];
    [panel setContentSize:NSMakeSize(380, MAX(104, NSHeight(stack.frame) + 36))];

    if (state->done.load(std::memory_order_acquire))
    {
        [bar stopAnimation:nil];
        return state->result;
    }

    state->panel = panel;
    state->statusLabel = status;
    NSWindow* host = NSApp.keyWindow ?: NSApp.mainWindow;
    if (host && host.visible && !host.attachedSheet)
    {
        state->host = host;
        [host beginSheet:panel completionHandler:nil];
        while (!state->done.load(std::memory_order_acquire))
        {
            @autoreleasepool {
                NSEvent* event = [NSApp nextEventMatchingMask:NSEventMaskAny
                    untilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]
                    inMode:NSDefaultRunLoopMode dequeue:YES];
                if (event) [NSApp sendEvent:event];
            }
        }
        if (state->host && state->panel)
        {
            [state->host endSheet:state->panel];
            [state->panel orderOut:nil];
            state->host = nil;
            state->panel = nil;
        }
    }
    else
    {
        state->modal = true;
        [panel center];
        while (!state->done.load(std::memory_order_acquire))
            [NSApp runModalForWindow:panel];
        state->modal = false;
        [panel orderOut:nil];
    }
    [bar stopAnimation:nil];
    return state->result;
}
namespace
{
NSModalResponse run_alert_on_window(NSAlert* alert, NSWindow* host)
{
    if (!host || !host.visible || host.attachedSheet)
        return [alert runModal];
    __block NSModalResponse response = NSModalResponseCancel;
    __block BOOL done = NO;
    [alert beginSheetModalForWindow:host completionHandler:^(NSModalResponse result) {
        response = result;
        done = YES;
        [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined
            location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0
            context:nil subtype:0 data1:0 data2:0] atStart:YES];
    }];
    while (!done)
    {
        @autoreleasepool {
            NSEvent* event = [NSApp nextEventMatchingMask:NSEventMaskAny
                untilDate:[NSDate distantFuture]
                inMode:NSDefaultRunLoopMode dequeue:YES];
            if (event) [NSApp sendEvent:event];
        }
    }
    return response;
}
}
bool EngineDataService::prepare(NSString* fsgame, NSString* manifestPath)
{
    NSWindow* host = NSApp.keyWindow ?: NSApp.mainWindow;
    // Recover first, before payload checks: restoring a prior installation does not require this app's DB.
    NSDictionary* check = xr_installation_work(@"Checking installation…", ^(void (^report)(NSString*)) {
        try
        {
            const auto base = base_path(fsgame);
            if (pending(base).count)
            {
                report(@"Recovering interrupted installation…");
                NSDictionary* recovery = recover(fsgame);
                if (recovery[@"error"]) return @{@"stage": @"recovery", @"error": recovery[@"error"]};
            }
        }
        catch (const std::exception& error) { return @{@"stage": @"recovery", @"error": @(error.what())}; }
        NSDictionary* failures = InstallationService::preflight(fsgame, @"", @"", manifestPath, false);
        if (!failures.count) return @{@"ready": @YES};
        for (NSString* key in failures)
            if (![key isEqual:@"db"]) return @{@"stage": @"repair", @"error": failures[key]};
        report(@"Verifying bundled engine data…");
        try
        {
            NSDictionary* db = payload(manifestPath);
            bool first = is_first_installation(snapshot(base_path(fsgame)), db[@"volumes"]);
            return @{@"needsInstall": @YES, @"firstInstall": @(first)};
        }
        catch (const std::exception& error) { return @{@"stage": @"payload", @"error": @(error.what())}; }
    });
    if ([check[@"ready"] boolValue]) return true;
    if (check[@"error"])
    {
        NSAlert* alert = [NSAlert new];
        alert.messageText = [check[@"stage"] isEqual:@"recovery"] ? @"Engine data recovery failed" :
            [check[@"stage"] isEqual:@"payload"] ? @"Reinstall the Darwin app" : @"Installation needs repair";
        alert.informativeText = check[@"error"];
        run_alert_on_window(alert, host);
        return false;
    }
    NSString* backup = backup_path(fsgame);
    NSAlert* confirm = [NSAlert new];
    confirm.messageText = @"Darwin needs its EngineDB installed to work.";
    confirm.informativeText = [check[@"firstInstall"] boolValue]
        ? @"On first installation, this backs up and clears gamedata except configs/localization.ltx, configs/axr_options.ltx and configs/cache_dbg.ltx. Files are removed only after the backup is verified."
        : @"This update backs up and replaces the engine folders with this build's EngineDB. Files are removed only after the backup is verified.";
    [confirm addButtonWithTitle:@"Install"]; [confirm addButtonWithTitle:@"Cancel"];
    if (run_alert_on_window(confirm, host) != NSAlertFirstButtonReturn) return false;
    NSDictionary* result = xr_installation_work(@"Backing up and installing engine data…", ^(void (^report)(NSString*)) {
        return install(fsgame, backup, manifestPath, report);
    });
    if (result[@"unchanged"]) return !InstallationService::preflight(fsgame, @"", @"", manifestPath, false).count;
    NSAlert* done = [NSAlert new];
    done.messageText = result[@"error"] ? @"Engine data installation failed" : @"Engine data installed";
    done.informativeText = result[@"error"] ?: @"";
    [done addButtonWithTitle:@"OK"];
    if (result[@"backup"]) [done addButtonWithTitle:@"Show Backup in Finder"];
    if (run_alert_on_window(done, host) == NSAlertSecondButtonReturn)
        [NSWorkspace.sharedWorkspace selectFile:nil inFileViewerRootedAtPath:result[@"backup"]];
    return !result[@"error"] && !InstallationService::preflight(fsgame, @"", @"", manifestPath, false).count;
}

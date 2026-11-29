#include "xr_launcher_services.h"
#include "xr_save_metadata.h"
#include <cstring>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sys/stat.h>
#include <unistd.h>
#include <limits.h>
#include "../xr_save_load_request.h"

namespace {
NSString* character_label(NSString* name)
{
    return [name isEqualToString:@"st_actor_generic_name"] ? @"Debug" : name;
}

NSString* location_label(NSString* location)
{
    // Launcher UI is English; retain unfamiliar level IDs rather than inventing a label.
    static NSDictionary* const levels = @{@"fake_start":@"Test map", @"k00_marsh":@"Great Swamps", @"l01_escape":@"Cordon",
        @"k01_darkscape":@"Darkscape", @"l02_garbage":@"Garbage", @"l03_agroprom":@"Agroprom",
        @"l03u_agr_underground":@"Agroprom Underground", @"l04_darkvalley":@"Dark Valley", @"l04u_labx18":@"Lab X-18",
        @"l05_bar":@"Rostok", @"l06_rostok":@"Wild Territory", @"l07_military":@"Army Warehouses",
        @"l08_yantar":@"Yantar", @"l08u_brainlab":@"Lab X-16", @"l09_deadcity":@"Dead City",
        @"l10_limansk":@"Limansk", @"l10_red_forest":@"Red Forest", @"l10_radar":@"Radar",
        @"l10u_bunker":@"Lab X-19", @"l11_hospital":@"Hospital", @"l11_pripyat":@"Pripyat",
        @"l12_stancia":@"CNPP South", @"l12_stancia_2":@"CNPP North", @"l12u_sarcofag":@"Sarcophagus",
        @"l12u_control_monolith":@"Monolith Control Center", @"l13_generators":@"Generators", @"l13u_warlab":@"War Lab",
        @"zaton":@"Zaton", @"jupiter":@"Jupiter", @"jupiter_underground":@"Jupiter Underground",
        @"pripyat":@"Outskirts", @"labx8":@"Lab X-8", @"y04_pole":@"Meadow"};
    return location.length ? (levels[location] ?: location) : @"Unavailable";
}
} // namespace

NSDictionary* SaveCatalog::save_metadata(NSString* path)
{
    NSDictionary* attributes = [NSFileManager.defaultManager attributesOfItemAtPath:path error:nil];
    if ([attributes[NSFileSize] unsignedLongLongValue] > 128 * 1024 * 1024) return @{};
    NSData* data = [NSData dataWithContentsOfFile:path options:NSDataReadingMappedIfSafe error:nil];
    if (!data) return @{};
    auto metadata = xr_save::parse((const uint8_t*)data.bytes, data.length);
    auto text = [](const std::string& value) -> NSString* {
        return [[NSString alloc] initWithUTF8String:value.c_str()] ?:
            [[NSString alloc] initWithBytes:value.data() length:value.size() encoding:NSWindowsCP1251StringEncoding] ?: @"";
    };
    return @{@"character":character_label(text(metadata.character)), @"location":location_label(text(metadata.location))};
}

// Save thumbnails are the renderer's 128x128 BC1/DXT1 DDS images. Decode only
// the selected save, with strict bounds, without initializing a graphics device.
NSImage* SaveCatalog::save_thumbnail(NSString* path)
{
    NSDictionary* attributes = [NSFileManager.defaultManager attributesOfItemAtPath:path error:nil];
    if ([attributes[NSFileSize] unsignedLongLongValue] > 4 * 1024 * 1024) return nil;
    NSData* data = [NSData dataWithContentsOfFile:path];
    if (data.length < 128) return nil;
    const uint8_t* bytes = (const uint8_t*)data.bytes;
    auto word = [&](size_t offset) { uint32_t value; memcpy(&value, bytes + offset, 4); return value; };
    const uint32_t width = word(16), height = word(12);
    if (word(0) != 0x20534444 || word(4) != 124 || word(76) != 32 ||
        word(84) != 0x31545844 || !width || !height || width > 1024 || height > 1024) return nil;
    const size_t blocksX = (width + 3) / 4, blocksY = (height + 3) / 4;
    if (data.length < 128 + blocksX * blocksY * 8) return nil;
    NSBitmapImageRep* bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nil
        pixelsWide:width pixelsHigh:height bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES
        isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:width * 4 bitsPerPixel:32];
    if (!bitmap) return nil;
    for (size_t by = 0; by < blocksY; ++by) for (size_t bx = 0; bx < blocksX; ++bx)
    {
        const uint8_t* block = bytes + 128 + (by * blocksX + bx) * 8;
        uint16_t c0, c1; memcpy(&c0, block, 2); memcpy(&c1, block + 2, 2);
        uint8_t colors[4][4] = {};
        auto color = [&](unsigned i, uint16_t value) {
            colors[i][0] = ((value >> 11) & 31) * 255 / 31;
            colors[i][1] = ((value >> 5) & 63) * 255 / 63;
            colors[i][2] = (value & 31) * 255 / 31; colors[i][3] = 255;
        };
        color(0, c0); color(1, c1);
        for (unsigned c = 0; c < 3; ++c)
        {
            colors[2][c] = c0 > c1 ? (2 * colors[0][c] + colors[1][c]) / 3 : (colors[0][c] + colors[1][c]) / 2;
            colors[3][c] = c0 > c1 ? (colors[0][c] + 2 * colors[1][c]) / 3 : 0;
        }
        colors[2][3] = 255; colors[3][3] = c0 > c1 ? 255 : 0;
        uint32_t indices; memcpy(&indices, block + 4, 4);
        for (unsigned y = 0; y < 4; ++y) for (unsigned x = 0; x < 4; ++x)
            if (bx * 4 + x < width && by * 4 + y < height)
                memcpy(bitmap.bitmapData + (by * 4 + y) * bitmap.bytesPerRow + (bx * 4 + x) * 4,
                    colors[(indices >> (2 * (y * 4 + x))) & 3], 4);
    }
    NSImage* image = [[NSImage alloc] initWithSize:NSMakeSize(width, height)];
    [image addRepresentation:bitmap]; return image;
}

NSString* SaveCatalog::load_issue(NSString* path, NSString* name)
{
    const char* utf8 = name.UTF8String;
    if (!utf8) return @"The save name cannot be read as Unicode. Rename it before loading.";
    std::string issue = xr_save::load_name_issue(utf8);
    if (!issue.empty()) return @(issue.c_str());
    // ALifeStorageManager reserves five bytes in its 520-byte path buffer.
    if (strlen(path.fileSystemRepresentation) > 515)
        return @"The save path is too long for the engine. Shorten the installation path or save name.";
    NSDictionary* attributes = [NSFileManager.defaultManager attributesOfItemAtPath:path error:nil];
    if (![attributes[NSFileType] isEqual:NSFileTypeRegular])
        return @"The save is missing or is not a regular file. Restore it before loading.";
    FILE* file = fopen(path.fileSystemRepresentation, "rb");
    if (!file) return @"The save cannot be read. Check its permissions before loading.";
    uint32_t header[3] = {};
    const size_t count = fread(header, 1, sizeof(header), file);
    fclose(file);
    if (count != sizeof(header) || header[0] != 0xffffffff || !header[2] ||
        [attributes[NSFileSize] unsignedLongLongValue] <= sizeof(header))
        return @"The save header is damaged or incomplete. Restore a backup before loading.";
    if (header[1] < 6)
        return @"This save uses an older format the engine cannot load. Use a compatible save.";
    return @"";
}

#include <sys/stat.h>
namespace {
std::mutex saveCacheMutex;
std::string user_cache_dir()
{
    char path[PATH_MAX];
    size_t size = confstr(_CS_DARWIN_USER_CACHE_DIR, path, sizeof(path));
    if (!size || size > sizeof(path)) return {};
    std::error_code error;
    auto canonical = std::filesystem::weakly_canonical(path, error);
    return error ? std::string(path) : canonical.string();
}
uint64_t path_hash(const std::string& text)
{
    uint64_t hash = 14695981039346656037ull;
    for (unsigned char c : text) { hash ^= c; hash *= 1099511628211ull; }
    return hash;
}
std::filesystem::path save_cache_file(const std::string& folder)
{
    auto root = user_cache_dir();
    if (root.empty() || folder.empty()) return {};
    char name[17];
    std::snprintf(name, sizeof(name), "%016llx", (unsigned long long)path_hash(folder));
    return std::filesystem::path(root) / "com.elseform.AnomalyDXMT" / "launcher" / "saves" / name;
}
bool read_u32(std::istream& in, uint32_t& value)
{
    in.read(reinterpret_cast<char*>(&value), 4);
    return bool(in);
}
bool write_u32(std::ostream& out, uint32_t value)
{
    out.write(reinterpret_cast<const char*>(&value), 4);
    return bool(out);
}
bool read_text(std::istream& in, std::string& value)
{
    uint32_t count = 0;
    if (!read_u32(in, count) || count > 1024 * 1024) return false;
    value.resize(count);
    if (count) in.read(value.data(), count);
    return bool(in);
}
bool write_text(std::ostream& out, const std::string& value)
{
    if (value.size() > 1024 * 1024) return false;
    return write_u32(out, (uint32_t)value.size()) && (out.write(value.data(), value.size()), bool(out));
}
// Version 2 stores a missing character as an empty string.
constexpr uint32_t saveCacheVersion = 2;
struct SaveRecord { uint64_t bytes = 0; int64_t mtime = 0; std::string character, location, issue; bool complete = false; };
bool load_save_cache(const std::filesystem::path& file, const std::string& folder, std::map<std::string, SaveRecord>& records)
{
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    char magic[4] = {};
    uint32_t version = 0;
    in.read(magic, 4);
    std::string stored;
    if (!in || std::string(magic, 4) != "XRSV" || !read_u32(in, version) || version != saveCacheVersion || !read_text(in, stored) || stored != folder)
        return false;
    uint32_t count = 0;
    if (!read_u32(in, count) || count > 100000) return false;
    for (uint32_t i = 0; i < count; ++i)
    {
        SaveRecord record;
        std::string name;
        uint8_t complete = 0;
        if (!read_text(in, name) || !in.read(reinterpret_cast<char*>(&record.bytes), 8) ||
            !in.read(reinterpret_cast<char*>(&record.mtime), 8) || !read_text(in, record.character) ||
            !read_text(in, record.location) || !read_text(in, record.issue) ||
            !in.read(reinterpret_cast<char*>(&complete), 1))
            return false;
        record.complete = complete != 0;
        records.emplace(std::move(name), std::move(record));
    }
    return true;
}
bool store_save_cache(const std::filesystem::path& file, const std::string& folder, const std::map<std::string, SaveRecord>& records)
{
    if (file.empty()) return false;
    std::error_code error;
    if (std::filesystem::is_symlink(file, error)) return false;
    std::filesystem::create_directories(file.parent_path(), error);
    if (error || std::filesystem::is_symlink(file.parent_path())) return false;
    auto temporary = file;
    temporary += ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write("XRSV", 4);
        if (!write_u32(out, saveCacheVersion) || !write_text(out, folder) || !write_u32(out, (uint32_t)records.size())) return false;
        for (const auto& item : records)
        {
            uint8_t complete = item.second.complete ? 1 : 0;
            if (!write_text(out, item.first)) return false;
            out.write(reinterpret_cast<const char*>(&item.second.bytes), 8);
            out.write(reinterpret_cast<const char*>(&item.second.mtime), 8);
            if (!out || !write_text(out, item.second.character) || !write_text(out, item.second.location) ||
                !write_text(out, item.second.issue))
                return false;
            out.write(reinterpret_cast<const char*>(&complete), 1);
            if (!out) return false;
        }
    }
    int descriptor = open(temporary.c_str(), O_RDONLY);
    if (descriptor >= 0) { fsync(descriptor); close(descriptor); }
    if (rename(temporary.c_str(), file.c_str()) != 0) { unlink(temporary.c_str()); return false; }
    return true;
}
bool file_stamp(const char* path, uint64_t& bytes, int64_t& mtime)
{
    struct stat status {};
    if (!path || stat(path, &status) != 0 || !S_ISREG(status.st_mode)) return false;
    bytes = (uint64_t)status.st_size;
    mtime = (int64_t)status.st_mtimespec.tv_sec * 1000000000LL + status.st_mtimespec.tv_nsec;
    return true;
}
std::string utf8(NSString* text) { return text.UTF8String ? text.UTF8String : std::string(); }
} // namespace

// Saves always use shared appdata; obsolete isolation preferences cannot change it.
NSArray<NSDictionary*>* SaveCatalog::list_saves()
{
    NSFileManager* files = NSFileManager.defaultManager;
    NSString* folder = InstallationService::runner_appdata_path(@"savedgames");
    std::string folderPath = utf8(folder);
    auto cacheFile = save_cache_file(folderPath);
    std::map<std::string, SaveRecord> cached;
    {
        std::lock_guard<std::mutex> guard(saveCacheMutex);
        load_save_cache(cacheFile, folderPath, cached);
    }
    std::set<std::string> present;
    NSMutableArray<NSDictionary*>* saves = [NSMutableArray new];
    for (NSString* file in [files contentsOfDirectoryAtPath:folder error:nil] ?: @[])
    {
        if (![file.pathExtension.lowercaseString isEqualToString:@"scop"])
            continue;
        NSString* name = file.stringByDeletingPathExtension;
        NSString* path = [folder stringByAppendingPathComponent:file];
        NSDate* date = [files attributesOfItemAtPath:path error:nil][NSFileModificationDate];
        uint64_t bytes = 0;
        int64_t mtime = 0;
        bool stamped = file_stamp(path.fileSystemRepresentation, bytes, mtime);
        auto found = cached.find(utf8(file));
        bool hit = stamped && found != cached.end() && found->second.complete &&
            found->second.bytes == bytes && found->second.mtime == mtime;
        present.insert(utf8(file));
        NSString* issue = hit ? @(found->second.issue.c_str()) : load_issue(path, name);
        [saves addObject:@{@"name": name, @"date": date ?: NSDate.distantPast,
            @"character": hit ? character_label(@(found->second.character.c_str())) : @"",
            @"location": hit ? location_label(@(found->second.location.c_str())) : @"Unavailable", @"path": path,
            @"issue": issue, @"metaPending": @(stamped && !hit && !issue.length),
            @"bytes": @(bytes), @"mtime": @(mtime),
            @"thumbnail": [[folder stringByAppendingPathComponent:name] stringByAppendingPathExtension:@"dds"]}];
    }
    {
        std::lock_guard<std::mutex> guard(saveCacheMutex);
        std::map<std::string, SaveRecord> current;
        load_save_cache(cacheFile, folderPath, current);
        for (auto it = current.begin(); it != current.end();)
        {
            if (!present.count(it->first)) it = current.erase(it);
            else ++it;
        }
        store_save_cache(cacheFile, folderPath, current);
    }
    [saves sortUsingComparator:^NSComparisonResult(NSDictionary* a, NSDictionary* b) {
        NSComparisonResult order = [b[@"date"] compare:a[@"date"]];
        return order == NSOrderedSame ? [a[@"name"] compare:b[@"name"]] : order;
    }];
    return saves;
}

bool SaveCatalog::remember_save(NSString* path, NSNumber* bytes, NSNumber* mtime, NSDictionary* metadata, NSString* issue)
{
    uint64_t actualBytes = 0;
    int64_t actualMtime = 0;
    if (!file_stamp(path.fileSystemRepresentation, actualBytes, actualMtime) ||
        actualBytes != bytes.unsignedLongLongValue || actualMtime != mtime.longLongValue) return false;
    if (!metadata[@"character"]) return true;
    NSString* folder = path.stringByDeletingLastPathComponent;
    std::string folderPath = utf8(folder);
    auto cacheFile = save_cache_file(folderPath);
    std::lock_guard<std::mutex> guard(saveCacheMutex);
    std::map<std::string, SaveRecord> records;
    load_save_cache(cacheFile, folderPath, records);
    SaveRecord record;
    record.bytes = bytes.unsignedLongLongValue;
    record.mtime = mtime.longLongValue;
    record.character = utf8(metadata[@"character"]);
    record.location = utf8(metadata[@"location"]);
    record.issue = utf8(issue);
    record.complete = true;
    records[utf8(path.lastPathComponent)] = std::move(record);
    store_save_cache(cacheFile, folderPath, records);
    return true;
}

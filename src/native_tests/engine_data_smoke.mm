#import <Cocoa/Cocoa.h>
#include "../xrEngine/darwin/launcher/xr_engine_data.h"
#include "installation_fixture.h"
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <sys/file.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>

namespace fs = std::filesystem;
static int failures;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); ++failures; } } while (0)
static void put(const fs::path& p, const char* text) { fs::create_directories(p.parent_path()); std::ofstream(p) << text; }
static std::string get(const fs::path& p) { std::ifstream file(p); return {std::istreambuf_iterator<char>(file), {}}; }
int main(int argc, char** argv)
{
    @autoreleasepool {
        char scratch[] = "/tmp/anomaly-engine-data.XXXXXX"; CHECK(mkdtemp(scratch));
        const fs::path root(scratch), game = root / "Anomaly With Spaces", manifest = root / "BUILD-MANIFEST.json";
        installation_fixture(game); installation_manifest_fixture(manifest);
        NSString* fsgame = @((game / "fsgame.ltx").c_str()); NSString* mp = @(manifest.c_str());
        auto backup = [&] { return EngineDataService::backup_path(fsgame); };
        if (argc == 3 && std::string(argv[1]) == "--manifest") {
            NSString* actualManifest = @(argv[2]);
            put(game / "gamedata/configs/axr_options.ltx", "preserved-real-payload");
            NSDictionary* actual = EngineDataService::install(fsgame, backup(), actualManifest);
            if (actual[@"error"]) fprintf(stderr, "%s\n", [actual[@"error"] UTF8String]);
            CHECK(!actual[@"error"]); CHECK(!EngineDataService::issue(fsgame, actualManifest));
            CHECK(get(game / "gamedata/configs/axr_options.ltx") == "preserved-real-payload");
            fs::remove_all(root);
            printf("signed app payload installation: %s\n", failures ? "FAILED" : "passed");
            return failures ? 1 : 0;
        }
        auto dirty = [&] {
            put(game / "gamedata/configs/localization.ltx", "localization");
            put(game / "gamedata/configs/axr_options.ltx", "options\r\nexact");
            put(game / "gamedata/configs/cache_dbg.ltx", "debug");
            put(game / "gamedata/configs/obsolete.ltx", "old");
            put(game / "gamedata/scripts/sub/old.script", "old-script");
            put(game / "gamedata/materials/old.bin", "old-material");
            put(game / "gamedata/shaders/old.ps", "old-shader");
            put(game / "db/mods/other.db0", "other-db");
            put(game / "gamedata/textures/keep.dds", "texture");
        };
        auto original = [&] {
            CHECK(get(game / "gamedata/configs/obsolete.ltx") == "old");
            CHECK(get(game / "gamedata/scripts/sub/old.script") == "old-script");
            CHECK(get(game / "db/mods/other.db0") == "other-db");
            CHECK(get(game / "gamedata/configs/axr_options.ltx") == "options\r\nexact");
        };
        CHECK(!EngineDataService::issue(fsgame, mp));
        CHECK(!fs::exists(game / ".darwin-backups"));
        dirty(); CHECK(EngineDataService::issue(fsgame, mp)); original(); // Inspection/refusal changes nothing.
        NSString* firstBackup = backup();
        NSDictionary* result = EngineDataService::install(fsgame, firstBackup, mp);
        if (result[@"error"]) fprintf(stderr, "%s\n", [result[@"error"] UTF8String]);
        CHECK(!result[@"error"]); CHECK(result[@"backup"]);
        CHECK(!EngineDataService::issue(fsgame, mp)); CHECK(!EngineDataService::issue(fsgame, mp));
        for (auto name : {"localization.ltx", "axr_options.ltx", "cache_dbg.ltx"}) CHECK(fs::exists(game / "gamedata/configs" / name));
        CHECK(get(game / "gamedata/configs/axr_options.ltx") == "options\r\nexact");
        CHECK(get(game / "db/files.db0") == "base-fixture");
        CHECK(get(game / "gamedata/textures/keep.dds") == "texture");
        CHECK(!fs::exists(game / "gamedata/scripts")); CHECK(!fs::exists(game / "db/mods/other.db0"));
        CHECK(get(fs::path(firstBackup.fileSystemRepresentation) / "db/mods/other.db0") == "other-db");
        NSString* unused = backup(); CHECK(EngineDataService::install(fsgame, unused, mp)[@"unchanged"]); CHECK(!fs::exists(unused.fileSystemRepresentation));
        dirty();
        // A failed/corrupt payload cannot start a backup or modify the installation.
        put(root / "EngineDB/00_modded_exes_gamedata.db0", "corrupt");
        unused = backup(); CHECK(EngineDataService::install(fsgame, unused, mp)[@"error"]); CHECK(!fs::exists(unused.fileSystemRepresentation)); original();
        fs::remove(root / "EngineDB/00_modded_exes_gamedata.db0"); CHECK(EngineDataService::issue(fsgame, mp));
        installation_manifest_fixture(manifest);
        // Unsafe descendants and mutation ancestors never follow a link.
        fs::create_symlink(root / "outside", game / "gamedata/scripts/link");
        CHECK(EngineDataService::install(fsgame, backup(), mp)[@"error"]); original(); fs::remove(game / "gamedata/scripts/link");
        fs::create_directory_symlink(root / "EngineDB", game / "db/mods/link");
        CHECK(EngineDataService::issue(fsgame, mp)); fs::remove(game / "db/mods/link");
        // Failed backup destination leaves originals intact.
        unused = backup(); put(fs::path(unused.fileSystemRepresentation), "blocked");
        CHECK(EngineDataService::install(fsgame, unused, mp)[@"error"]); original(); fs::remove(unused.fileSystemRepresentation);
        // Denied backup writes stop before cleanup.
        fs::permissions(game / ".darwin-backups", fs::perms::owner_read | fs::perms::owner_exec);
        CHECK(EngineDataService::install(fsgame, backup(), mp)[@"error"]); original();
        fs::permissions(game / ".darwin-backups", fs::perms::owner_all);
        // A second installer cannot enter the same transaction.
        int lock = open((game / ".darwin-backups/.install.lock").c_str(), O_RDWR);
        CHECK(lock >= 0 && flock(lock, LOCK_EX | LOCK_NB) == 0);
        CHECK(EngineDataService::install(fsgame, backup(), mp)[@"error"]); original(); flock(lock, LOCK_UN); close(lock);
        // Reinspect after backup, before any cleanup.
        result = EngineDataService::install(fsgame, backup(), mp, nil, ^(NSString* state) {
            if ([state isEqual:@"prepared"]) put(game / "gamedata/configs/changed.ltx", "external-change");
        });
        CHECK(result[@"error"]); original(); CHECK(get(game / "gamedata/configs/changed.ltx") == "external-change");
        fs::remove(game / "gamedata/configs/changed.ltx");
        // Inject failures after destructive cleanup and after replacement; both restore originals.
        for (NSString* phase in @[@"cleared", @"installed"])
        {
            result = EngineDataService::install(fsgame, backup(), mp, nil, ^(NSString* state) {
                if ([state isEqual:phase]) throw std::runtime_error("injected installation failure");
            });
            CHECK(result[@"error"]); original();
        }
        // Terminate in the mutation phase, then recover using the production journal.
        NSString* legacyBackup = backup();
        pid_t child = fork();
        if (child == 0) {
            EngineDataService::install(fsgame, legacyBackup, mp, nil, ^(NSString* state) { if ([state isEqual:@"cleared"]) _exit(77); });
            _exit(1);
        }
        int status = 0; waitpid(child, &status, 0); CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 77);
        CHECK(EngineDataService::issue(fsgame, mp));
        // Schema-1 backups made before the full-gamedata scope flag remain recoverable.
        NSString* legacyJournal = [legacyBackup stringByAppendingPathComponent:@"manifest.json"];
        NSMutableDictionary* legacy = [NSJSONSerialization JSONObjectWithData:[NSData dataWithContentsOfFile:legacyJournal]
            options:NSJSONReadingMutableContainers error:nil];
        [legacy removeObjectForKey:@"all_gamedata"];
        [[NSJSONSerialization dataWithJSONObject:legacy options:0 error:nil] writeToFile:legacyJournal atomically:YES];
        result = EngineDataService::recover(fsgame); CHECK(!result[@"error"]); original();
        // A corrupt interrupted backup blocks recovery without deleting current data.
        NSString* corruptBackup = backup();
        child = fork();
        if (child == 0) {
            EngineDataService::install(fsgame, corruptBackup, mp, nil, ^(NSString* state) { if ([state isEqual:@"installed"]) _exit(77); });
            _exit(1);
        }
        waitpid(child, &status, 0); CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 77);
        const fs::path corrupt(corruptBackup.fileSystemRepresentation);
        put(corrupt / "gamedata/configs/obsolete.ltx", "damaged");
        CHECK(EngineDataService::recover(fsgame)[@"error"]);
        CHECK(get(game / "db/mods/00_modded_exes_gamedata.db0") == "engine-db-fixture");
        CHECK(!fs::exists(game / "gamedata/configs/obsolete.ltx"));
        put(corrupt / "gamedata/configs/obsolete.ltx", "old");
        CHECK(!EngineDataService::recover(fsgame)[@"error"]); original();
        // Multiple volume sets replace the complete previous set.
        NSMutableDictionary* multi = [[NSJSONSerialization JSONObjectWithData:[NSData dataWithContentsOfFile:mp] options:NSJSONReadingMutableContainers error:nil] mutableCopy];
        multi[@"engine_db"][@"volumes"][@"00_modded_exes_gamedata.db1"] = multi[@"engine_db"][@"volumes"][@"00_modded_exes_gamedata.db0"];
        [[NSJSONSerialization dataWithJSONObject:multi options:0 error:nil] writeToFile:mp atomically:YES];
        put(root / "EngineDB/00_modded_exes_gamedata.db1", "engine-db-fixture");
        result = EngineDataService::install(fsgame, backup(), mp); CHECK(!result[@"error"]); CHECK(!EngineDataService::issue(fsgame, mp));
        CHECK(get(game / "db/mods/00_modded_exes_gamedata.db1") == "engine-db-fixture");
        // A clean Anomaly-shaped installation without configs or engine DB is prepared too.
        fs::remove_all(game / "gamedata/configs"); fs::remove_all(game / "db/mods");
        put(game / "gamedata/levels/test/level.bin", "level");
        put(game / "gamedata/textures/ui/test.dds", "texture");
        result = EngineDataService::install(fsgame, backup(), mp); CHECK(!result[@"error"]); CHECK(!EngineDataService::issue(fsgame, mp));
        CHECK(!fs::exists(game / "gamedata/levels"));
        CHECK(!fs::exists(game / "gamedata/textures"));

        // A first installation backs up every loose gamedata path, preserving only three configs.
        char freshScratch[] = "/tmp/anomaly-fresh.XXXXXX"; CHECK(mkdtemp(freshScratch));
        const fs::path freshRoot(freshScratch), freshGame = freshRoot / "Fresh Anomaly", freshManifest = freshRoot / "BUILD-MANIFEST.json";
        installation_fixture(freshGame); installation_manifest_fixture(freshManifest);
        fs::remove(freshGame / "db/mods/00_modded_exes_gamedata.db0");
        const char* freshFiles[][2] = {
            {"gamedata/configs/localization.ltx", "localization-data"},
            {"gamedata/configs/axr_options.ltx", "options\r\nexact-data"},
            {"gamedata/configs/cache_dbg.ltx", "debug-data"},
            {"gamedata/configs/obsolete.ltx", "obsolete-data"},
            {"gamedata/levels/weath/level.bin", "level-data"},
            {"gamedata/textures/act/act_arm.dds", "texture-data"},
            {"gamedata/meshes/custom.ogf", "mesh-data"},
            {"gamedata/sounds/custom.ogg", "sound-data"},
            {"gamedata/spawns/all.spawn", "spawn-data"},
            {"gamedata/.hidden", "hidden-data"},
            {"gamedata/localization.ltx", "not-a-preserved-config"},
            {"gamedata/configs/nested/cache_dbg.ltx", "not-a-preserved-nested-config"}
        };
        for (const auto& file : freshFiles) put(freshGame / file[0], file[1]);
        fs::create_directories(freshGame / "gamedata/custom/empty");
        NSString* freshFsgame = @((freshGame / "fsgame.ltx").c_str());
        NSString* freshMp = @(freshManifest.c_str());
        auto freshBackup = [&] { return EngineDataService::backup_path(freshFsgame); };
        auto freshOriginal = [&] {
            for (const auto& file : freshFiles) CHECK(get(freshGame / file[0]) == file[1]);
            CHECK(fs::is_directory(freshGame / "gamedata/custom/empty"));
            CHECK(!fs::exists(freshGame / "db/mods/00_modded_exes_gamedata.db0"));
        };
        // A link outside the old engine-only roots is rejected before backup or cleanup.
        fs::create_symlink(freshRoot / "outside", freshGame / "gamedata/levels/link");
        unused = freshBackup();
        CHECK(EngineDataService::install(freshFsgame, unused, freshMp)[@"error"]);
        CHECK(!fs::exists(unused.fileSystemRepresentation)); freshOriginal();
        fs::remove(freshGame / "gamedata/levels/link");
        // Failed backup writes also leave the broader first-install scope alone.
        fs::permissions(freshGame / ".darwin-backups", fs::perms::owner_read | fs::perms::owner_exec);
        CHECK(EngineDataService::install(freshFsgame, freshBackup(), freshMp)[@"error"]); freshOriginal();
        fs::permissions(freshGame / ".darwin-backups", fs::perms::owner_all);
        // Changes to arbitrary loose files after backup must prevent cleanup.
        result = EngineDataService::install(freshFsgame, freshBackup(), freshMp, nil, ^(NSString* state) {
            if ([state isEqual:@"prepared"]) put(freshGame / "gamedata/sounds/new.ogg", "external-change");
        });
        CHECK(result[@"error"]); freshOriginal();
        CHECK(get(freshGame / "gamedata/sounds/new.ogg") == "external-change");
        fs::remove(freshGame / "gamedata/sounds/new.ogg");
        for (NSString* phase in @[@"cleared", @"installed"])
        {
            result = EngineDataService::install(freshFsgame, freshBackup(), freshMp, nil, ^(NSString* state) {
                if ([state isEqual:phase]) throw std::runtime_error("injected first-install failure");
            });
            CHECK(result[@"error"]); freshOriginal();
        }
        // An interrupted full-scope transaction recovers arbitrary folders and empty directories.
        child = fork();
        if (child == 0) {
            EngineDataService::install(freshFsgame, freshBackup(), freshMp, nil,
                ^(NSString* state) { if ([state isEqual:@"cleared"]) _exit(77); });
            _exit(1);
        }
        waitpid(child, &status, 0); CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 77);
        CHECK(!EngineDataService::recover(freshFsgame)[@"error"]); freshOriginal();
        // Full-scope backup verification covers files outside the former engine roots.
        NSString* corruptFresh = freshBackup();
        child = fork();
        if (child == 0) {
            EngineDataService::install(freshFsgame, corruptFresh, freshMp, nil,
                ^(NSString* state) { if ([state isEqual:@"installed"]) _exit(77); });
            _exit(1);
        }
        waitpid(child, &status, 0); CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 77);
        const fs::path corruptFreshPath(corruptFresh.fileSystemRepresentation);
        put(corruptFreshPath / "gamedata/meshes/custom.ogf", "damaged");
        CHECK(EngineDataService::recover(freshFsgame)[@"error"]);
        CHECK(get(freshGame / "db/mods/00_modded_exes_gamedata.db0") == "engine-db-fixture");
        put(corruptFreshPath / "gamedata/meshes/custom.ogf", "mesh-data");
        CHECK(!EngineDataService::recover(freshFsgame)[@"error"]); freshOriginal();
        NSString* completeFresh = freshBackup();
        result = EngineDataService::install(freshFsgame, completeFresh, freshMp);
        CHECK(!result[@"error"]); CHECK(!EngineDataService::issue(freshFsgame, freshMp));
        for (const auto& file : freshFiles)
        {
            CHECK(get(fs::path(completeFresh.fileSystemRepresentation) / file[0]) == file[1]);
            const std::string relative(file[0]);
            const bool preserved = relative == "gamedata/configs/localization.ltx" ||
                relative == "gamedata/configs/axr_options.ltx" || relative == "gamedata/configs/cache_dbg.ltx";
            if (preserved) CHECK(get(freshGame / file[0]) == file[1]);
            else CHECK(!fs::exists(freshGame / file[0]));
        }
        CHECK(fs::is_directory(fs::path(completeFresh.fileSystemRepresentation) / "gamedata/custom/empty"));
        CHECK(!fs::exists(freshGame / "gamedata/custom"));
        for (const auto& entry : fs::directory_iterator(freshGame / "gamedata")) CHECK(entry.path().filename() == "configs");
        fs::remove_all(freshRoot);
        fs::remove_all(root);
        printf("engine-data: %s\n", failures ? "FAILED" : "passed");
        return failures ? 1 : 0;
    }
}

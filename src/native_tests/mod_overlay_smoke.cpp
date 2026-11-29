// native port: standalone physical-view contract; no game or source installation writes.
#include "../xrCore/darwin/mod_overlay.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <atomic>
#include <cctype>
#include <thread>
#include <unistd.h>
namespace fs = std::filesystem;
static int failures;
#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " #x "\n"; ++failures; } } while (0)
static void write(const fs::path& p, const std::string& data) { fs::create_directories(p.parent_path()); std::ofstream(p, std::ios::binary) << data; }
static std::string read(const std::string& p) { std::ifstream f(p); return std::string(std::istreambuf_iterator<char>(f), {}); }
int main(int argc, char** argv) {
 if (argc == 4) {
  xr_mod::ModOverlay v; std::string error;
  if (!v.load_mo2(argv[1],argv[2],argv[3],error)) { std::cerr << error << '\n'; return 1; }
  std::vector<xr_mod::Entry> entries;
  v.list(std::string(argv[3])+"/db/mods",entries);
  std::cout << "Profile: " << v.profile() << "\nSurviving mod archives:\n";
  for (const auto& e:entries) std::cout << e.name << " -> " << e.physical << '\n';
  std::cout << "MCM options: " << v.resolve(std::string(argv[3])+"/gamedata/configs/axr_options.ltx") << '\n';
  return 0;
 }
 char pattern[]="/tmp/xr_mod_profile_XXXXXX"; const char* tmp=mkdtemp(pattern); if(!tmp)return 2;
 const fs::path root(tmp), game=root/"Game", instance=root/"Organizer";
 write(game/"gamedata/configs/common.ltx","base");
 write(instance/"ModOrganizer.ini","[General]\r\nselected_profile=@ByteArray(Minimal)\r\n[Settings]\r\n");
 write(instance/"profiles/Minimal/modlist.txt","\xef\xbb\xbf# generated\r\n+High\r\n+Group_separator\r\n-LowDisabled\r\n+Low\r\n");
 write(instance/"mods/Low/gamedata/configs/common.ltx","low");
 write(instance/"mods/High/GameData/Configs/Common.LTX","high");
 write(instance/"mods/Low/db/mods/same.db0","low archive");
 write(instance/"mods/High/db/mods/same.db0","high archive");
 write(instance/"mods/Low/db/mods/z.db0","low z");
 write(instance/"mods/High/db/mods/a.db0","high a");
 write(instance/"mods/High/meta.ini","metadata");
 write(instance/"mods/High/gamedata/configs/hidden.ltx.mohidden","hidden");
 write(instance/"mods/High/.git/config","private");
 write(instance/"mods/High/gamedata/ignored/.xrignore","ignore");
 write(instance/"mods/High/appdata/shaders_cache/mod.cache","mod appdata");
 fs::create_directories(instance/"overwrite");
 const std::vector<fs::path> excluded{
  ".DS_Store", "desktop.ini", "SAVandT.exe", "fomod/ModuleConfig.xml",
  "gamedata/configs/.ds_store", "gamedata/configs/DESKTOP.INI",
  "gamedata/configs/asset.ltx.BAK", "gamedata/configs/asset.ltx.OlD",
  "gamedata/configs/savandt.EXE", "gamedata/FoMoD/nested.xml",
  "gamedata/configs/backup.old/normal.ltx", "appdata/configs/user.ltx.bak"
 };
 const std::vector<fs::path> allowed{
  "gamedata/configs/desktop.ini.ltx", "gamedata/configs/asset.old.ltx",
  "gamedata/configs/asset.ltx.bak1", "gamedata/configs/meta.ini",
  "gamedata/configs/SAVandT.exe.ltx", "gamedata/myfomod/normal.xml",
  "gamedata/levels/example/level"
 };
 for(const auto& layer:{game,instance/"mods/High",instance/"overwrite"}) {
  for(const auto& relative:excluded) write(layer/relative,"excluded");
  for(const auto& relative:allowed) write(layer/relative,"allowed");
 }
 xr_mod::ModOverlay v; std::string error;
 CHECK(v.load_mo2(instance.string(),"",game.string(),error));
 CHECK(v.active()); CHECK(v.profile()=="Minimal");
 const auto check_exclusions=[&] {
  for(const auto& relative:excluded) {
   std::string key=relative.generic_string();
   for(char& c:key)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
   CHECK(v.resolve((game/relative).string()).empty());
   CHECK(v.resolve(relative.generic_string()).empty());
   CHECK(v.resolve_indexed(key).empty());
  }
  for(const char* directory:{"fomod","gamedata/FoMoD","gamedata/configs/backup.old"}) {
   std::vector<xr_mod::Entry> blocked;
   CHECK(v.list((game/directory).string(),blocked) && blocked.empty());
  }
  for(const auto& relative:allowed) CHECK(read(v.resolve((game/relative).string()))=="allowed");
  std::vector<xr_mod::Entry> configs;
  CHECK(v.list((game/"gamedata/configs").string(),configs));
  for(const char* name:{".ds_store","DESKTOP.INI","asset.ltx.BAK","asset.ltx.OlD","savandt.EXE","backup.old"})
   for(const auto& entry:configs) CHECK(entry.name!=name);
 };
 check_exclusions();
 CHECK(v.prewarm()>0);
 check_exclusions();
 write(instance/"overwrite/gamedata/configs/created.old","live overwrite backup");
 CHECK(v.resolve((game/"gamedata/configs/created.old").string()).empty());
 CHECK(read(v.resolve((game/"gamedata/configs/common.ltx").string()))=="high");
 CHECK(read(v.resolve((game/"db/mods/same.db0").string()))=="high archive");
 std::vector<xr_mod::Entry> entries; CHECK(v.list((game/"db/mods").string(),entries)); CHECK(entries.size()==3);
 CHECK(!fs::exists(v.resolve((game/"meta.ini").string())));
 CHECK(!fs::exists(v.resolve((game/"gamedata/configs/hidden.ltx.mohidden").string())));
 CHECK(!fs::exists(v.resolve((game/".git/config").string())));
 CHECK(fs::exists(v.resolve((game/"gamedata/ignored/.xrignore").string())));
 CHECK(v.prewarm()>0);
 CHECK(read(v.resolve_indexed("gamedata/configs/common.ltx"))=="high");
 CHECK(v.resolve_indexed("gamedata/configs/common.ltx")==
       v.resolve((game/"gamedata/configs/common.ltx").string()));
 // A prewarmed immutable winner must still be shadowed by live overwrite additions,
 // both in reads and in directory listings, and recover after overwrite removal.
 CHECK(v.list((game/"gamedata/configs").string(),entries));
 CHECK(!fs::exists(v.resolve((game/"gamedata/configs/new.ltx").string())));
 write(instance/"overwrite/gamedata/configs/common.ltx","overwrite");
 write(instance/"overwrite/gamedata/configs/new.ltx","new overwrite");
 CHECK(read(v.resolve((game/"gamedata/configs/common.ltx").string()))=="overwrite");
 CHECK(read(v.resolve((game/"gamedata/configs/new.ltx").string()))=="new overwrite");
 CHECK(v.list((game/"gamedata/configs").string(),entries));
 bool found_new=false,found_override=false;
 for(const auto& e:entries) {
  if(e.name=="new.ltx")found_new=read(e.physical)=="new overwrite";
  if(e.name=="common.ltx")found_override=read(e.physical)=="overwrite";
 }
 CHECK(found_new); CHECK(found_override);
 fs::remove(instance/"overwrite/gamedata/configs/common.ltx");
 fs::remove(instance/"overwrite/gamedata/configs/new.ltx");
 CHECK(read(v.resolve((game/"gamedata/configs/common.ltx").string()))=="high");
 CHECK(!fs::exists(v.resolve((game/"gamedata/configs/new.ltx").string())));
 CHECK(v.list((game/"gamedata/configs").string(),entries));
 for(const auto& e:entries)CHECK(e.name!="new.ltx");
 // ModOverlay copies share the immutable cache: concurrent readers keep priority
 // and case behavior, including a cached miss, without racing directory creation.
 std::atomic<bool> consistent{true}; std::vector<std::thread> readers;
 for(int i=0;i<4;++i)readers.emplace_back([&,copy=v] {
  for(int j=0;j<100;++j) {
   if(read(copy.resolve((game/"GAMEDATA/CONFIGS/COMMON.LTX").string()))!="high")consistent=false;
   if(fs::exists(copy.resolve((game/"gamedata/configs/new.ltx").string())))consistent=false;
  }
 });
 for(auto& reader:readers)reader.join(); CHECK(consistent.load());
 write(game/"appdata_darwin/logs/new.log","live");
 CHECK(read(v.resolve((game/"appdata_darwin/logs/new.log").string()))=="live");
 // Live paths walk only mods that ship appdata; base and a mod still merge, and a
 // base file added during play is seen.
 write(game/"appdata/shaders_cache/base.cache","base appdata");
 CHECK(read(v.resolve((game/"appdata/shaders_cache/mod.cache").string()))=="mod appdata");
 CHECK(read(v.resolve((game/"appdata/shaders_cache/base.cache").string()))=="base appdata");
 CHECK(v.list((game/"appdata/shaders_cache").string(),entries) && entries.size()==2);
 CHECK(!v.list((root/"outside").string(),entries));
 // Refresh metadata explicitly after coordinated mod-layer mutations. Copies must
 // observe the same reset; configuration and already loaded resources are untouched.
 {
  const fs::path refresh_root=root/"Refresh", refresh_game=refresh_root/"Game", mo=refresh_root/"Organizer";
  write(mo/"ModOrganizer.ini","[General]\nselected_profile=Test\n");
  write(mo/"profiles/Test/modlist.txt","+High\n+Low\n");
  const fs::path high=mo/"mods/High/gamedata/configs", low=mo/"mods/Low/gamedata/configs";
  fs::create_directories(refresh_game);
  fs::create_directories(mo/"overwrite");
  write(high/"winner.ltx","high"); write(low/"winner.ltx","low");
  write(high/"rename.ltx","rename source"); write(low/"rename.ltx","rename fallback");
  write(high/"nested/only.ltx","high nested"); write(low/"nested/only.ltx","low nested");
  xr_mod::ModOverlay overlay; CHECK(overlay.load_mo2(mo.string(),"",refresh_game.string(),error));
  CHECK(overlay.prewarm()>0);
  const auto logical=[&](const char* name){return (refresh_game/"gamedata/configs"/name).string();};
  const auto listed=[&](const xr_mod::ModOverlay& view,const char* name,const char* data){
   std::vector<xr_mod::Entry> result;
   if(!view.list((refresh_game/"gamedata/configs").string(),result))return false;
   for(const auto& e:result)if(e.name==name)return read(e.physical)==data;
   return false;
  };
  CHECK(read(overlay.resolve(logical("winner.ltx")))=="high");
  CHECK(!fs::exists(overlay.resolve(logical("created.ltx"))));
  CHECK(!fs::exists(overlay.resolve(logical("renamed.ltx"))));
  auto copy=overlay;
  fs::remove(high/"winner.ltx");
  fs::rename(high/"rename.ltx",high/"renamed.ltx");
  write(low/"created.ltx","created after miss");
  fs::remove_all(high/"nested");
  overlay.invalidate_cache();
  for(const auto* current:{&overlay,&copy}) {
   CHECK(read(current->resolve(logical("winner.ltx")))=="low");
   CHECK(listed(*current,"winner.ltx","low"));
   CHECK(read(current->resolve(logical("rename.ltx")))=="rename fallback");
   CHECK(read(current->resolve(logical("renamed.ltx")))=="rename source");
   CHECK(listed(*current,"renamed.ltx","rename source"));
   CHECK(read(current->resolve(logical("created.ltx")))=="created after miss");
   CHECK(listed(*current,"created.ltx","created after miss"));
   CHECK(read(current->resolve(logical("nested/only.ltx")))=="low nested");
  }
  // A reset through a copy must likewise reach the original, and remain repeatable.
  fs::remove(low/"created.ltx"); copy.invalidate_cache(); copy.invalidate_cache();
  CHECK(!fs::exists(overlay.resolve(logical("created.ltx"))));
  write(mo/"overwrite/gamedata/configs/winner.ltx","live overwrite");
  CHECK(read(overlay.resolve(logical("winner.ltx")))=="live overwrite");
  overlay.invalidate_cache();
  CHECK(read(copy.resolve(logical("winner.ltx")))=="live overwrite");
  fs::remove(mo/"overwrite/gamedata/configs/winner.ltx");
  CHECK(read(copy.resolve(logical("winner.ltx")))=="low");
  write(refresh_game/"appdata_darwin/logs/live.log","runner data");
  overlay.invalidate_cache();
  CHECK(read(overlay.resolve((refresh_game/"appdata_darwin/logs/live.log").string()))=="runner data");
  overlay.clear(); overlay.invalidate_cache();
  CHECK(read(copy.resolve(logical("winner.ltx")))=="low");
  xr_mod::ModOverlay inactive; inactive.invalidate_cache(); CHECK(!inactive.active());
 }
 write(instance/"profiles/Minimal/modlist.txt","+Missing\n");
 CHECK(!v.load_mo2(instance.string(),"Minimal",game.string(),error)); CHECK(!error.empty()); CHECK(!v.active());
 write(instance/"profiles/Minimal/modlist.txt","+../escape\n");
 CHECK(!v.load_mo2(instance.string(),"Minimal",game.string(),error));
 CHECK(!v.load_mo2(instance.string(),"../escape",game.string(),error));
 // Configured directories and UTF-8 names must preserve their physical spelling.
 write(instance/"ModOrganizer.ini","[General]\nselected_profile=@ByteArray(Custom)\n[Settings]\nbase_directory=%BASE_DIR%/Data\nmod_directory=%BASE_DIR%/Packages\nprofiles_directory=%BASE_DIR%/Profiles\noverwrite_directory=%BASE_DIR%/Output\n");
 write(instance/"Data/Profiles/Custom/modlist.txt","+Mod With Spaces\n");
 write(instance/"Data/Packages/Mod With Spaces/gamedata/scripts/a.script","configured");
 fs::create_directories(instance/"Data/Output");
 CHECK(v.load_mo2(instance.string(),"",game.string(),error));
 bool saw_mod = false, saw_merge = false;
 CHECK(v.prewarm([&](std::string_view name, size_t completed, size_t total) {
  if (total) {
   CHECK(!saw_mod && !saw_merge && completed == 1 && total == 1 && name == "Mod With Spaces");
   saw_mod = true;
  } else {
   CHECK(saw_mod && !saw_merge && name.empty());
   saw_merge = true;
  }
 }) > 0);
 CHECK(saw_mod && saw_merge);
 CHECK(read(v.resolve((game/"gamedata/scripts/a.script").string()))=="configured");
 xr_mod::ModOverlay cancelled;
 CHECK(cancelled.load_mo2(instance.string(),"",game.string(),error));
 std::atomic_bool cancel_prewarm{true};
 CHECK(cancelled.prewarm({}, &cancel_prewarm)==0);
 cancel_prewarm=false;
 CHECK(cancelled.prewarm({}, &cancel_prewarm)>0);
 write(game/".anomaly-flattener/manifest.json","{}");
 CHECK(!v.load_mo2(instance.string(),"",game.string(),error)); CHECK(error.find("flattened")!=std::string::npos);
 fs::remove_all(root);
 if(!failures)std::cout<<"Mod overlay contract passed\n";
 return failures?1:0;
}

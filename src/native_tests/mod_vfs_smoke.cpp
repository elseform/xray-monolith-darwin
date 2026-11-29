// native port production LocatorAPI and native Lua IO over disposable MO2 fixtures.
#include "stdafx.h"
#include "stream_reader.h"
#include "../xrCore/darwin/mod_runtime.h"
extern "C" int (*xr_native_path_hook)(char*, size_t, const char*, const char*);
#include <filesystem>
#include "../xrEngine/darwin/xr_save_load_request.h"
#include <fstream>
#include <iostream>
#include <vector>
#include <thread>
#include <atomic>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#include "lfs.h"
}
LPCSTR get_modded_exes_name(){return "mod_vfs_smoke";}
xr_string get_modded_exes_version_string(){return "0";}
int get_modded_exes_version(){return 0;}
XRCORE_API u32 build_id=0;
XRCORE_API LPCSTR build_date="mod_vfs_smoke";
namespace f=std::filesystem;
static int failures;
static int preparation_calls;
static bool prepare_on_worker(const std::function<bool()>& work) {
 ++preparation_calls; bool result=false;
 std::thread worker([&] { result=work(); }); worker.join(); return result;
}
#define CHECK(x) do {if(!(x)){std::cerr<<__LINE__<<": " #x "\n";++failures;}}while(0)
static void write(const f::path& p,const std::string& data){f::create_directories(p.parent_path());std::ofstream(p,std::ios::binary)<<data;}
static void append_u32(std::string& s,uint32_t n){for(int i=0;i<4;++i)s.push_back(char(n>>(i*8)));}
static void append_u16(std::string& s,uint16_t n){s.push_back(char(n));s.push_back(char(n>>8));}
static void chunk(std::string& s,uint32_t id,const std::string& data){append_u32(s,id);append_u32(s,uint32_t(data.size()));s+=data;}
static void pack(const f::path& p,std::initializer_list<std::pair<std::string,std::string>> files){
 std::string s,header="[header]\nauto_load=true\nentry_point=$fs_root$\\gamedata\\\n";header.push_back(0);chunk(s,666,header);
 std::string data,table;uint32_t offset=uint32_t(s.size()+8);
 for(const auto& item:files){append_u16(table,uint16_t(item.first.size()+16));append_u32(table,item.second.size());append_u32(table,item.second.size());append_u32(table,0);table+=item.first;append_u32(table,offset);data+=item.second;offset+=item.second.size();}
 chunk(s,0,data);chunk(s,1,table);write(p,s);
}
static std::string read_game(const char* name){IReader* r=FS.r_open("$game_config$",name);CHECK(r);if(!r)return {};std::string text(static_cast<const char*>(r->pointer()),r->length());FS.r_close(r);return text;}
int main(int argc,char** argv){
 // A new process must recover the persisted view without inheriting provider caches.
 if(argc==3 && std::string(argv[1])=="--persisted") {
  const f::path root(argv[2]); xr_mod::ModOverlay fresh; std::string error;
  CHECK(fresh.load_mo2((root/"organizer").string(),"Minimal",(root/"game").string(),error));
  auto contents=[&](const char* name) { std::ifstream in(fresh.resolve((root/"game/gamedata/configs"/name).string())); return std::string(std::istreambuf_iterator<char>(in),{}); };
  CHECK(contents("plugins/provider.ltx")=="short");
  CHECK(contents("plugins/generated.ltx")=="generated Lua config");
  CHECK(contents("plugins/engine_created.ltx")=="engine-created config");
  std::fflush(stdout); std::fflush(stderr);
  _exit(failures?1:0);
 }
 xr_set_command_line(argc,argv);
 char tmp[]="/tmp/xr_mod_vfs_XXXXXX";char* dir=mkdtemp(tmp);if(!dir)return 2;
 f::path scratch(dir),game=scratch/"game",mo=scratch/"organizer";
 write(game/"fsgame.ltx","$app_data_root$ = true | false | $fs_root$ | appdata\\\n$arch_dir$ = false | false | $fs_root$ | db\\\n$arch_mods$ = false | false | $arch_dir$ | mods\\\n$game_data$ = true | true | $fs_root$ | gamedata\\\n$game_config$ = true | false | $game_data$ | configs\\\n$game_scripts$ = true | false | $game_data$ | scripts\\\n$logs$ = true | false | $app_data_root$ | logs\\\n");
 f::create_directories(game/"appdata"); f::create_directories(game/"appdata_darwin");
 write(mo/"ModOrganizer.ini","[General]\nselected_profile=@ByteArray(Minimal)\n");write(mo/"profiles/Minimal/modlist.txt","+high\n+low\n");
 write(mo/"mods/high/gamedata/configs/shared.ltx","high loose");
 write(mo/"mods/low/gamedata/configs/shared.ltx","low loose");
 write(game/"gamedata/configs/plugins/provider.ltx","base config");
 write(mo/"mods/low/gamedata/configs/plugins/provider.ltx","low config");
 write(mo/"mods/high/gamedata/configs/plugins/provider.ltx","[settings]\nvalue = initial\n");
 write(mo/"mods/low/gamedata/scripts/low.script","--low");
 write(mo/"mods/low/gamedata/configs/low_only.ltx","low only");
 write(game/"gamedata/configs/base_only.ltx","base only");
 write(mo/"mods/high/gamedata/scripts/high.script","--high");
 write(mo/"mods/high/gamedata/configs/hidden.ltx.mohidden","hidden");
 f::create_symlink("shared.ltx",mo/"mods/high/gamedata/configs/provider_link.ltx");
 write(mo/"mods/low/gamedata/ignored/.xrignore","ignore");write(mo/"mods/high/gamedata/ignored/not_loaded.ltx","ignored");
 pack(mo/"mods/low/db/mods/same.db0",{{"configs\\unique_low.ltx","leak"},{"configs\\same.ltx","low"}});
 pack(mo/"mods/high/db/mods/same.db0",{{"configs\\same.ltx","high"}});
 pack(mo/"mods/low/db/mods/z.db0",{{"configs\\cross.ltx","low-z"},{"configs\\shared.ltx","archived"}});
 pack(mo/"mods/high/db/mods/a.db0",{{"configs\\cross.ltx","high-a"}});
 write(mo/"overwrite/gamedata/configs/overwrite.ltx","overwrite");
 for(const auto& layer:{game,mo/"mods/high",mo/"overwrite"})
  for(const char* name:{".DS_Store","desktop.ini","old.ltx.BAK","old.ltx.OLD","SAVandT.exe","fomod/ModuleConfig.xml"})
   write(layer/"gamedata/configs"/name,"excluded");
 // Packed providers use the same rules as loose files.
 pack(mo/"mods/high/db/mods/exclusions.db0",{
  {"configs\\packed.ltx.bak","backup"},{"configs\\packed.ltx.old","old"},
  {"configs\\.DS_Store","metadata"},{"configs\\DESKTOP.INI","metadata"},
  {"configs\\SAVandT.exe","tool"},{"configs\\FoMoD\\nested.xml","installer"},
  {"configs\\kept.old.ltx","keep archive member"}
 });
 // The profile can override the alias table itself; keep the logical root at the base game.
 { std::ifstream in(game/"fsgame.ltx"); std::string aliases(std::istreambuf_iterator<char>(in),{});
   aliases += "$game_saves$ = true | false | $app_data_root$ | savedgames\\\n";
   write(mo/"overwrite/fsgame.ltx",aliases);
   write(game/"fsgame.ltx","$app_data_root$ = true | false | $fs_root$ | appdata\\\n"); }
 setenv("DARWIN_APPDATA_RUNNER_PATHS","user.ltx,savedgames,logs,shaders_cache,screenshots,console_history.txt,imgui.ini",1);
 setenv("DARWIN_MO2_INSTANCE",mo.c_str(),1);unsetenv("DARWIN_MO2_PROFILE");
 xr_mod_set_prepare_runner(prepare_on_worker);
 std::string preparation_error;
 setenv("DARWIN_MO2_PROFILE","Missing",1);
 CHECK(!xr_mod_prepare_for_launch(game.string(),preparation_error) && !preparation_error.empty());
 unsetenv("DARWIN_MO2_PROFILE");
 CHECK(xr_mod_prepare_for_launch(game.string(),preparation_error) && preparation_error.empty());
 Core._initialize("xray",nullptr,TRUE,(game/"fsgame.ltx").c_str());
 CHECK(preparation_calls==0); // The frontend handoff is consumed, without rebuilding the view.
 CHECK(read_game("shared.ltx")=="high loose");CHECK(read_game("same.ltx")=="high");CHECK(read_game("cross.ltx")=="low-z");CHECK(read_game("overwrite.ltx")=="overwrite");
 {
  const std::string grown(20 * 1024, 'G');
  write(mo/"overwrite/gamedata/configs/overwrite.ltx", grown);
  CHECK(read_game("overwrite.ltx")==grown);
  write(mo/"overwrite/gamedata/configs/overwrite.ltx","overwrite");
  CHECK(read_game("overwrite.ltx")=="overwrite");
 }
 CHECK(!FS.exist("$game_config$","unique_low.ltx"));CHECK(!FS.exist("$game_config$","hidden.ltx.mohidden"));CHECK(!FS.exist("$game_data$","ignored\\not_loaded.ltx"));
 for(const char* name:{".DS_Store","desktop.ini","old.ltx.BAK","old.ltx.OLD","SAVandT.exe",
                       "packed.ltx.bak","packed.ltx.old","fomod\\ModuleConfig.xml","FoMoD\\nested.xml"})
  CHECK(!FS.exist("$game_config$",name));
 CHECK(read_game("kept.old.ltx")=="keep archive member");
 FS_FileSet entries;FS.file_list(entries,"$game_scripts$",FS_ListFiles,"*.script");CHECK(entries.size()==2);
 CStreamReader* streamed=FS.rs_open("$game_config$","cross.ltx");CHECK(streamed);if(streamed){char data[5];streamed->r(data,5);CHECK(std::string(data,5)=="low-z");FS.r_close(streamed);}
 // Engine-created content lands in overwrite and can be reopened at the logical name.
 IWriter* w=FS.w_open("$game_config$","created.ltx");CHECK(w);if(w){w->w("created",7);FS.w_close(w);}CHECK(read_game("created.ltx")=="created");CHECK(f::exists(mo/"overwrite/gamedata/configs/created.ltx"));CHECK(!f::exists(game/"gamedata/configs/created.ltx"));
 string_path created, renamed, subdir_renamed, existing_overwrite;
 FS.update_path(created,"$game_config$","created.ltx"); FS.update_path(renamed,"$game_config$","renamed.ltx");
 FS.update_path(subdir_renamed,"$game_config$","subdir\\renamed.ltx");
 FS.update_path(existing_overwrite,"$game_config$","overwrite.ltx");
 FS.file_rename(created,renamed); CHECK(read_game("renamed.ltx")=="created");
 CHECK(!f::exists(mo/"overwrite/gamedata/configs/created.ltx"));
 CHECK(f::exists(mo/"overwrite/gamedata/configs/renamed.ltx"));
 string_path missing_destination; FS.update_path(missing_destination,"$game_config$","absent_parent/new.ltx");
 FS.file_rename(created,missing_destination);
 CHECK(!f::exists(mo/"overwrite/gamedata/configs/absent_parent"));
 CHECK(!f::exists(game/"gamedata/configs/absent_parent"));
 FS.file_rename(renamed,existing_overwrite,false);
 CHECK(read_game("renamed.ltx")=="created");
 CHECK(read_game("overwrite.ltx")=="overwrite");
 FS.file_rename(renamed,subdir_renamed);
 CHECK(read_game("subdir\\renamed.ltx")=="created");
 CHECK(!f::exists(mo/"overwrite/gamedata/configs/renamed.ltx"));
 CHECK(f::exists(mo/"overwrite/gamedata/configs/subdir/renamed.ltx"));
 CHECK(!f::exists(game/"gamedata/configs/subdir"));
 FS.file_delete(subdir_renamed); CHECK(!FS.exist("$game_config$","subdir\\renamed.ltx"));
 CHECK(!f::exists(mo/"overwrite/gamedata/configs/subdir/renamed.ltx"));
 f::remove(mo/"overwrite/gamedata/configs/subdir");
 // Overwriting a destination present in both overwrite and a mod layer must replace overwrite only.
 write(mo/"overwrite/gamedata/configs/shared.ltx","old overwrite");
 IWriter* over_w=FS.w_open("$game_config$","over_src.ltx"); CHECK(over_w);
 if(over_w){over_w->w("new shared",10);FS.w_close(over_w);}
 string_path over_src, shared_logical;
 FS.update_path(over_src,"$game_config$","over_src.ltx");
 FS.update_path(shared_logical,"$game_config$","shared.ltx");
 FS.file_rename(over_src,shared_logical,true);
 CHECK(read_game("shared.ltx")=="new shared");
 CHECK(!f::exists(mo/"overwrite/gamedata/configs/over_src.ltx"));
 { std::ifstream in(mo/"mods/high/gamedata/configs/shared.ltx");
   CHECK(std::string(std::istreambuf_iterator<char>(in),{})=="high loose"); }
 f::remove(mo/"overwrite/gamedata/configs/shared.ltx");
 CHECK(read_game("shared.ltx")=="high loose");
 // Archive-backed files cannot be physically renamed and must not mutate m_files or create directories.
 string_path cross_src; FS.update_path(cross_src,"$game_config$","cross.ltx");
 FS.file_rename(cross_src,missing_destination);
 CHECK(!f::exists(mo/"overwrite/gamedata/configs/absent_parent"));
 CHECK(!f::exists(game/"gamedata/configs/absent_parent"));
 CHECK(FS.exist("$game_config$","cross.ltx"));
 CHECK(!FS.exist("$game_config$","absent_parent\\new.ltx"));
 CHECK(read_game("cross.ltx")=="low-z");
 xr_native_path_hook=xr_mod_translate_path; lua_State* L=luaL_newstate();CHECK(L);if(L){luaL_openlibs(L);luaopen_lfs(L);lua_pop(L,1);lua_pushstring(L,(game/"gamedata/configs/shared.ltx").c_str());lua_setglobal(L,"loose");lua_pushstring(L,(game/"gamedata/configs/cross.ltx").c_str());lua_setglobal(L,"archived");lua_pushstring(L,(game/"gamedata/configs/lua_created.ltx").c_str());lua_setglobal(L,"output");
 lua_pushstring(L,(game/"gamedata/configs").c_str());lua_setglobal(L,"configs");
 const int visibility=luaL_dostring(L,R"lua(
   assert(lfs.attributes(loose, 'size') == 10, 'attributes bypasses winning mod')
   assert(lfs.symlinkattributes(loose, 'mode') == 'file')
   assert(lfs.symlinkattributes(configs..'/provider_link.ltx','mode')=='link')
   assert(lfs.attributes(configs..'/provider_link.ltx','size')==10)
   local attributes={sentinel=true}; assert(lfs.attributes(loose, attributes)==attributes)
   assert(attributes.size==10 and attributes.sentinel)
   assert(lfs.attributes(loose).mode=='file')
   assert(lfs.touch(loose, 100, 200)); assert(lfs.attributes(loose,'modification')==200)
   assert(lfs.touch(loose)); assert(lfs.attributes(loose,'modification')>200)
   local lock=assert(lfs.lock_dir(configs)); lock:free()
   local orphan_iter, orphan_dir=lfs.dir(configs); orphan_iter=nil; orphan_dir=nil; collectgarbage()
   assert(lfs.mkdir(configs..'/new_lfs_dir')); assert(lfs.rmdir(configs..'/new_lfs_dir'))
   local cwd=assert(lfs.currentdir()); assert(lfs.chdir(configs))
   assert(lfs.currentdir():match('/game/gamedata/configs$'))
   assert(lfs.attributes('shared.ltx','size')==10)
   assert(lfs.attributes('base_only.ltx','size')==9)
   local relative=assert(io.open('low_only.ltx','rb')); assert(relative:read('*a')=='low only'); relative:close()
   local names={}; for name in lfs.dir('.') do names[name]=true end
   assert(names['shared.ltx'] and names['low_only.ltx'] and names['base_only.ltx'])
   assert(lfs.chdir('..')); assert(lfs.currentdir():match('/game/gamedata$'))
   assert(lfs.chdir(cwd)); assert(lfs.currentdir()==cwd)
   assert(not lfs.chdir(configs..'/missing'))
   assert(not lfs.lock_dir(configs..'/missing'))
   local seen={}; for name in lfs.dir(configs) do
     assert(not seen[name], 'duplicate entry: '..name); seen[name]=true
   end
   assert(seen['.'] and seen['..'] and seen['shared.ltx'])
   assert(seen['low_only.ltx'] and seen['base_only.ltx'] and seen['overwrite.ltx'])
   assert(not seen['cross.ltx'] and not seen['hidden.ltx.mohidden'])
   for _,name in ipairs({'.DS_Store','desktop.ini','old.ltx.BAK','old.ltx.OLD','SAVandT.exe','fomod/ModuleConfig.xml'}) do
     assert(io.open(configs..'/'..name,'rb') == nil)
     assert(lfs.attributes(configs..'/'..name) == nil)
     assert(not seen[name])
   end
   assert(lfs.attributes(archived) == nil)
   assert(not pcall(lfs.dir, configs..'/missing'))
   assert(not pcall(lfs.dir, loose))
   local iter, dir = lfs.dir(configs); dir:close(); dir:close()
   assert(not pcall(iter, dir)); collectgarbage()
 )lua");
 if(visibility)std::cerr<<lua_tostring(L,-1)<<'\n';CHECK(visibility==0);
 const int status=luaL_dostring(L,"local f=assert(io.open(loose,'rb')); assert(f:read('*a')=='high loose'); f:close(); assert(io.open(archived,'rb')==nil); local w=assert(io.open(output,'wb')); w:write('lua'); w:close(); local r=assert(io.open(output,'rb')); assert(r:read('*a')=='lua'); r:close()");
 if(status)std::cerr<<lua_tostring(L,-1)<<'\n';CHECK(status==0);lua_close(L);}
 CHECK(f::exists(mo/"overwrite/gamedata/configs/lua_created.ltx"));
 // native port item 3: actual GAMMA consumers rewrite configs through save_as()/io.open.
 // Cache paths and misses first, then exercise production writers without invalidation.
 const auto plugin=game/"gamedata/configs/plugins/provider.ltx";
 const auto generated=game/"gamedata/configs/plugins/generated.ltx";
 const auto engine_created=game/"gamedata/configs/plugins/engine_created.ltx";
 auto disk=[](const f::path& p) { std::ifstream in(p); return std::string(std::istreambuf_iterator<char>(in),{}); };
 std::vector<xr_mod::Entry> plugin_entries;
 CHECK(xr_mod_overlay().list(plugin.parent_path().string(),plugin_entries));
 CHECK(xr_mod_read_path(plugin.c_str())==(mo/"mods/high/gamedata/configs/plugins/provider.ltx").string());
 CHECK(!f::exists(xr_mod_read_path(generated.c_str())));
 CHECK(!f::exists(xr_mod_read_path(engine_created.c_str())));
 string_path plugin_logical,engine_created_logical;
 FS.update_path(plugin_logical,"$game_config$","plugins\\provider.ltx");
 FS.update_path(engine_created_logical,"$game_config$","plugins\\engine_created.ltx");
 {
  CInifile config(plugin_logical,FALSE,FALSE,FALSE);
  config.w_string("settings","value","engine_saved_config");
  CHECK(config.save_as(plugin_logical));
 }
 CHECK(std::string(CInifile(plugin_logical).r_string("settings","value"))=="engine_saved_config");
 IWriter* config_writer=FS.w_open(engine_created_logical); CHECK(config_writer);
 if(config_writer){config_writer->w("engine-created config",21);FS.w_close(config_writer);}
 CHECK(read_game("plugins\\engine_created.ltx")=="engine-created config");
 L=luaL_newstate(); CHECK(L);
 std::atomic<bool> stop_readers{false},consistent{true}; std::vector<std::thread> readers;
 for(int i=0;i<4;++i) readers.emplace_back([&,copy=xr_mod_overlay()] {
  while(!stop_readers.load()) {
   if(copy.resolve(plugin.string())!=(mo/"mods/high/gamedata/configs/plugins/provider.ltx").string()) consistent=false;
   std::vector<xr_mod::Entry> listing;
   if(!copy.list(plugin.parent_path().string(),listing))consistent=false;
   bool found=false;for(const auto& e:listing)if(e.name=="provider.ltx")found=e.physical==(mo/"mods/high/gamedata/configs/plugins/provider.ltx").string();
   if(!found)consistent=false;
  }
 });
 if(L){
  luaL_openlibs(L);luaopen_lfs(L);lua_pop(L,1);
  lua_pushstring(L,plugin.c_str());lua_setglobal(L,"plugin");
  lua_pushstring(L,generated.c_str());lua_setglobal(L,"generated");
  const int mutation=luaL_dostring(L,R"lua(
   local function write(path,data)
     local out=assert(io.open(path,'wb'));assert(out:write(data));assert(out:close())
     local input=assert(io.open(path,'rb'));assert(input:read('*a')==data);input:close()
     assert(lfs.attributes(path,'size')==#data)
   end
   for i=1,20 do write(plugin,string.rep('longer config ',i)) end
   write(plugin,'short')
   assert(not io.open(generated,'rb'));write(generated,'generated Lua config')
   local names={};for name in lfs.dir(generated:match('^(.*)/')) do names[name]=true end
   assert(names['provider.ltx'] and names['generated.ltx'] and names['engine_created.ltx'])
  )lua");
  if(mutation)std::cerr<<lua_tostring(L,-1)<<'\n';CHECK(mutation==0);lua_close(L);
 }
 stop_readers=true;for(auto& reader:readers)reader.join();CHECK(consistent.load());
 CHECK(read_game("plugins\\provider.ltx")=="short");
 CHECK(disk(mo/"mods/high/gamedata/configs/plugins/provider.ltx")=="short");
 CHECK(disk(mo/"mods/low/gamedata/configs/plugins/provider.ltx")=="low config");
 CHECK(disk(game/"gamedata/configs/plugins/provider.ltx")=="base config");
 CHECK(!f::exists(mo/"overwrite/gamedata/configs/plugins/provider.ltx"));
 CHECK(disk(mo/"overwrite/gamedata/configs/plugins/generated.ltx")=="generated Lua config");
 CHECK(disk(mo/"overwrite/gamedata/configs/plugins/engine_created.ltx")=="engine-created config");
 CHECK(!f::exists(game/"gamedata/configs/plugins/generated.ltx"));
 // exec rather than fork-only: neither global ModOverlay nor parsed INI state survives.
 pid_t child;std::string executable=f::absolute(argv[0]).string(),fixture=scratch.string();
 char* child_args[]={executable.data(),const_cast<char*>("--persisted"),fixture.data(),nullptr};
 const int spawned=posix_spawn(&child,executable.c_str(),nullptr,nullptr,child_args,environ);CHECK(spawned==0);
 if(!spawned){int status;CHECK(waitpid(child,&status,0)==child);CHECK(WIFEXITED(status)&&WEXITSTATUS(status)==0);}
 // Preserve the engine's CP1251 save-name API and native UTF-8 disk names under an active mount.
 const char* slot="\xD2\xE5\xF1\xF2.scop";
 IWriter* save=FS.w_open("$game_saves$",slot);CHECK(save);if(save){save->w("save",4);FS.w_close(save);}
 string_path saves;FS.update_path(saves,"$game_saves$","");FS.rescan_path(saves,TRUE);
 CHECK(FS.exist("$game_saves$",slot));
 IReader* saved=FS.r_open("$game_saves$",slot);CHECK(saved);if(saved){CHECK(saved->length()==4);FS.r_close(saved);}
 CHECK(f::exists(game/u8"appdata/savedgames/Тест.scop"));
 // Launcher UTF-8 names bypass console parsing, then use the production options
 // parser and VFS. Parentheses and Unicode must reach the exact on-disk save.
 for(const std::string name : {u8"Тест Сохранение", u8"После ) client(fake)", u8"Ёжик — тест"}) {
  write(game/"appdata/savedgames"/(name+".scop"),name);
  FS.rescan_path(saves,TRUE);
  CHECK(xr_save::queue_startup_load(name));
  CHECK(xr_save::dispatch_startup_load([&](const std::string& server,const char* client) {
   CHECK(std::string(client)=="localhost");
   string256 parsed;_GetItem(server.c_str(),0,parsed,'/');strlwr(parsed);
   xr_strcat(parsed,".scop");
   IReader* input=FS.r_open("$game_saves$",parsed);CHECK(input);
   if(input){CHECK(std::string(static_cast<const char*>(input->pointer()),input->length())==name);FS.r_close(input);}
  }));
  CHECK(!xr_save::startup_load);
 }

 xr_mod_set_prepare_runner(nullptr);
 Core._destroy();unsetenv("DARWIN_APPDATA_RUNNER_PATHS");unsetenv("DARWIN_MO2_INSTANCE");f::remove_all(scratch);
 if(!failures)std::cout<<"MO2 production VFS and Lua IO passed\n";
 std::fflush(stdout); std::fflush(stderr);
 _exit(failures?1:0);
}

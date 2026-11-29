#include "stdafx.h"
#include "editor_launch.h"
#include "../../../xrCore/darwin/mod_runtime.h"
#include "../../launcher/SetupModel.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

namespace
{
bool take_value(int& index, int argc, char** argv, const char* name, std::string& value, std::string& error)
{
	if (std::strcmp(argv[index], name) != 0)
		return false;
	if (index + 1 >= argc || !argv[index + 1] || argv[index + 1][0] == '-')
	{
		error = std::string(name) + " needs a value";
		return true;
	}
	value = argv[++index];
	return true;
}

bool g_save_and_quit = false;
}

bool editor_prepare_filesystem(int argc, char** argv, const char*& fs_name, std::string& error)
{
	std::string project;
	g_save_and_quit = false;
	for (int index = 1; index < argc; ++index)
	{
		if (!argv[index])
			continue;
		if (std::strcmp(argv[index], "--save-and-quit") == 0)
		{
			g_save_and_quit = true;
			continue;
		}
		if (take_value(index, argc, argv, "--project", project, error) && !error.empty())
			return false;
	}

	namespace fs = std::filesystem;
	fs_name = fs::exists("fsgame.ltx") ? "fsgame.ltx" : "fs.ltx";
	if (std::strcmp(fs_name, "fs.ltx") == 0)
		return true;
	if (project.empty())
	{
		error = "This Anomaly folder needs --project. Editors read the project's sources and write its output mod.";
		return false;
	}
	unsetenv("DARWIN_MO2_INSTANCE");
	unsetenv("DARWIN_MO2_PROFILE");
	EditorSetup setup;
	setup.anomaly = fs::current_path().string();
	setup.project = project;
	const SetupReport report = evaluate_setup(setup);
	if (!report.ready())
	{
		error = report.anomaly_detail.empty() ? report.project_detail : report.anomaly_detail;
		return false;
	}
	if (!xr_editor_set_project(setup.anomaly.c_str(), report.project.root.c_str(), report.project.output.c_str(),
			project_layers(report.project), error))
		return false;
	const fs::path cache = fs::path(xr_editor_project_root()) / "editor" / "cache";
	const std::string cache_dir = cache.string();
	setenv("DXMT_LOG_PATH", cache_dir.c_str(), 1);
	setenv("DXMT_SHADER_CACHE_PATH", (cache_dir + "/").c_str(), 1);
	return true;
}

void editor_append_output_aliases()
{
	if (!xr_editor_output_active())
		return;
	const std::filesystem::path root(xr_editor_project_root());
	const auto add = [](const char* alias, const std::filesystem::path& folder)
	{
		if (FS.path_exist(alias))
			return;
		std::error_code error;
		std::filesystem::create_directories(folder, error);
		FS.append_path(alias, folder.string().c_str(), nullptr, FALSE);
	};
	add("$local_root$", root / "editor");
	add("$temp$", root / "editor" / "temp");
	add("$themes$", root / "editor" / "themes");
	// Sources resolve through the project layers; saves map to <project>/rawdata.
	if (!FS.path_exist("$server_data_root$"))
		FS.append_path("$server_data_root$", FS.get_path("$fs_root$")->m_Path, "rawdata\\", TRUE);
	if (!FS.path_exist("$game_fonts$") && FS.path_exist("$game_data$"))
		FS.append_path("$game_fonts$", FS.get_path("$game_data$")->m_Path, "fonts\\", FALSE);
}

bool editor_save_and_quit()
{
	return g_save_and_quit;
}

void editor_map_write_path(char* path, size_t capacity)
{
	if (!path || !path[0] || !capacity || !xr_editor_output_active())
		return;
	const std::string mapped = xr_editor_mapped_path(path);
	if (mapped.empty() || mapped.size() >= capacity)
		return;
	std::error_code error;
	const std::filesystem::path parent = std::filesystem::path(mapped).parent_path();
	if (!parent.empty())
		std::filesystem::create_directories(parent, error);
	std::snprintf(path, capacity, "%s", mapped.c_str());
}

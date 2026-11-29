// LevelEditor.cpp : Определяет точку входа для приложения.
//
#include "stdafx.h"

#include "Engine/XRayEditor.h"

#include "Editor/Utils/ContentView.h"
#include "Editor/Scene/LEPhysics.h"

#include "../xrECore/Editor/editor_launch.h"
#include <cstdio>
#include <cstdlib>

#include "../../xrEngine/std_classes.h"
#include "../../xrEngine/IGame_Persistent.h"
#include "../../xrEngine/XR_IOConsole.h"
#include "../../xrEngine/IGame_Level.h"
#include "../../xrEngine/x_ray.h"
#include "../../xrEngine/xr_input.h"


ECORE_API extern bool bIsLevelEditor;
void DragDrop(const xr_string&, int);

int main(int argc, char** argv)
{
	bIsLevelEditor = true;
	const char* fs_name = "fs.ltx";
	std::string launch_error;
	if (!editor_prepare_filesystem(argc, argv, fs_name, launch_error))
	{
		std::fprintf(stderr, "editor: %s\n", launch_error.c_str());
		std::_Exit(1);
	}
	Debug._initialize(false);
	Core._initialize("LevelEditor", ELogCallback, TRUE, fs_name);
	editor_append_output_aliases();
	// Keep reads on the logical game tree so archives and the overlay stay visible.
	const char* game_data = FS.get_path("$game_data$")->m_Path;
	const auto alias = [game_data](const char* name, const char* subdir)
	{
		if (!FS.path_exist(name))
			FS.append_path(name, game_data, subdir, TRUE);
	};
	// Level and object sources live in the project's rawdata layers.
	const char* rawdata = FS.get_path(_server_data_root_)->m_Path;
	const auto source = [rawdata](const char* name, const char* subdir)
	{
		if (!FS.path_exist(name))
			FS.append_path(name, rawdata, subdir, TRUE);
	};
	source(_objects_, "objects");
	source(_maps_, "levels");
	source(_groups_, "groups");
	alias(_sounds_, "sounds");
	alias(_omotion_, "anims");
	alias(_omotions_, "anims");
	alias(_smotion_, "anims");
	alias(_detail_objects_, "meshes");
	alias(_import_, "import");
	psDeviceFlags.set(rsFullscreen, false);

	// TUI queries NSScreen in its constructor. Initialize AppKit first.
	xr_platform_init(argc, argv);

	Tools = new CLevelTool();
	LTools = static_cast<CLevelTool*>(Tools);
	UI = new CLevelMain();
	UI->RegisterCommands();
	LUI = static_cast<CLevelMain*>(UI);
	Scene = new EScene();
	GContentView = new CContentView();
	g_SEFactoryManager = new XrSEFactoryManager();
	UIMainForm* form = new UIMainForm();
	pApp = new XRayEditor();
	GameMaterialLibraryEditors->Load();
	Msg("* Level Editor game materials: %u", unsigned(std::distance(
		GameMaterialLibraryEditors->FirstMaterial(), GameMaterialLibraryEditors->LastMaterial())));
	Console->Hide();
	::MainForm = form;
	UI->Push(form, false);
	form->Flags.set(IEditorWnd::F_NoDelete, true);
	GContentView->Init();
	UI->PushBegin(GContentView, false);
	GContentView->Flags.set(IEditorWnd::F_NoDelete, true);
	while (form->Frame())
	{
		if (g_pGamePersistent)
			g_pGamePersistent->UpdateParticles();
	}
	UI->Remove(GContentView);
	GContentView->Destroy();
	g_scene_physics.DestroyAll();
	g_scene_physics.DestroyObjectSpace();
	xr_delete(pApp);
	UI->Remove(form);
	xr_delete(form);
	::MainForm = nullptr;
	xr_delete(GContentView);
	xr_delete(g_SEFactoryManager);
	Core._destroy();
	return 0;
}

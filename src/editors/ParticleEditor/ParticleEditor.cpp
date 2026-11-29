#include "stdafx.h"
#include "../xrECore/Editor/editor_launch.h"

#include <cstdio>
#include <cstdlib>

extern xr_token2 actions_token_impl[];

int main(int argc, char** argv)
{
	const char* fs_name = "fs.ltx";
	std::string launch_error;
	if (!editor_prepare_filesystem(argc, argv, fs_name, launch_error))
	{
		std::fprintf(stderr, "editor: %s\n", launch_error.c_str());
		std::_Exit(1);
	}

	Debug._initialize(false);

	Core._initialize("Patricle", ELogCallback, TRUE, fs_name);
	editor_append_output_aliases();

	psDeviceFlags.set(rsFullscreen, false);

	actions_token = actions_token_impl;
	Tools = new CParticleTool();
	PTools = static_cast<CParticleTool*>(Tools);

	UI = new CParticleMain();
	UI->RegisterCommands();

	UIMainForm* form = new UIMainForm();
	::MainForm = form;
	UI->Push(form, false);

	if (editor_save_and_quit())
	{
		ExecCommand(COMMAND_SAVE);
		// Editor teardown still assumes a weather mixer and light-anim
		// resources created on the first frame. The files are already closed.
		std::_Exit(0);
	}

	while (form->Frame())
	{
	}

	xr_delete(form);
	Core._destroy();
	return 0;
}

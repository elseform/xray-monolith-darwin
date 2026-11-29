#include "stdafx.h"
#include "PluginLua.h"

#include <fstream>

CPluginLua::CPluginLua()
{
	Type = EPluginType::Lua;
}

void CPluginLua::Run()
{
	Msg("! Lua plugins are unavailable in the native editor.");
}

xr_string CPluginLua::ReadDesc() const
{
 return "Unavailable in the native editor";
}

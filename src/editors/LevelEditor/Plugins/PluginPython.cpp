#include "stdafx.h"
#include "PluginPython.h"

#include <fstream>

CPluginPython::CPluginPython()
{
	Type = EPluginType::Python;
}

void CPluginPython::Run()
{
	Msg("! Python plugins are unavailable in the native editor.");
}

xr_string CPluginPython::ReadDesc() const
{
 return "Unavailable in the native editor";
}

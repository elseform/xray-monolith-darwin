#include "stdafx.h"
#include "PluginManager.h"

CPluginsManagers* GPluginManager = nullptr;
CPluginsManagers& CPluginsManagers::Instance()
{
	if (GPluginManager == nullptr)
	{
		GPluginManager = new CPluginsManagers;
		GPluginManager->Init();
	}

	return *GPluginManager;
}

CPluginsManagers::~CPluginsManagers()
{
	for (IPluginBase* Plug : Plugins)
	{
		xr_delete(Plug);
	}
}

CPluginsManagers::CPluginsManagers() = default;

void CPluginsManagers::Reinit()
{
	for (IPluginBase* Plug : Plugins)
	{
		xr_delete(Plug);
	}
	Plugins.clear();

	Init();
}

void CPluginsManagers::Init()
{
	// Plugin runtimes are not available in the native editor yet.
}

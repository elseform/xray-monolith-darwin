#include "stdafx.h"
#include "SpawnSection.h"
#include "../../../xrServerEntities/xrServer_Objects.h"
#include "../../../xrServerEntities/xrServer_Objects_Abstract.h"

XrSEFactoryManager* g_SEFactoryManager = nullptr;
CSE_Abstract* XrSEFactoryManager::create_entity(LPCSTR section)
{
	return EditorSpawnClass(section) ? F_entity_Create(section) : nullptr;
}
void XrSEFactoryManager::destroy_entity(CSE_Abstract*& entity)
{
 F_entity_Destroy(entity);
}
void XrSEFactoryManager::reload()
{
 // The linked factory shares the editor session's settings and script engine.
 Msg("! Restart Level Editor to reload spawn definitions");
}

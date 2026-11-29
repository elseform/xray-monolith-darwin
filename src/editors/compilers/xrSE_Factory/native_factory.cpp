// Native adapter for iX-Ray r1.3.6 xrSE_Factory. Use Monolith server entities
// and scripts so spawn packets have the same ABI as the game and Level Editor.
#include "../../xrECore/stdafx.h"
#include "../../../xrServerEntities/xrServer_Objects.h"
#include "../../../xrServerEntities/xrServer_Objects_Abstract.h"
#include "../../../xrServerEntities/xrServer_Space.h"
#include "native_factory.h"
void compiler_factory_initialize()
{
    if (!pSettings) {
        string_path path;
        FS.update_path(path, "$game_config$", "system.ltx");
        pSettings = new CInifile(path);
    }
}
ISE_Abstract* compiler_create_entity(const char* section) { return F_entity_Create(section); }
void compiler_destroy_entity(ISE_Abstract*& entity)
{
    auto* object = dynamic_cast<CSE_Abstract*>(entity);
    F_entity_Destroy(object);
    entity = nullptr;
}

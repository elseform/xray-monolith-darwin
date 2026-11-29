#pragma once
#include "ThmProperties.h"

// Enumerate logical game paths through LocatorAPI, including archived assets.
class CContentView : public IEditorWnd
{
 friend class CLevelPreferences;
 enum class EViewMode { Tile, List };
 EViewMode ViewMode = EViewMode::List;
 xr_string CurrentDir, RootDir, VirtualPath;
 bool IsSpawnElement = false;
 FS_FileSet Objects, Thumbnails;
 CUIThmProperties Thumbnail;
 ImGuiTextFilter Filter;
 void RescanDirectory();
public:
 CContentView();
 void Init();
 void Destroy();
 void Draw() override;
 void LoadCustomIcons() {}
 void RemoveCustomIcon(const xr_string&) {}
 void RescanISEDirectory(const xr_string&) {}
};
extern CContentView* GContentView;

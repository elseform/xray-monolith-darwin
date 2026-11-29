#include "stdafx.h"

// The editor uses the detail manager's software preview. Game R4 supplies
// the instanced grass shaders and render passes for its hardware path.
void CDetailManager::hw_Load() { soft_Load(); }
void CDetailManager::hw_Unload() { soft_Unload(); }
void CDetailManager::hw_Render(light*) { soft_Render(); }

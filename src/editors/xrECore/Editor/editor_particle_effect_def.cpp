#include "stdafx.h"
#include "ParticleEffectActions.h"

// ParticleEffectDef.cpp sits next to the render-library action header.
// That header's virtual layout does not match the editor actions, so skip
// it and compile the definitions against Editor/ParticleEffectActions.h.
#define ParticleEffectActionsH
#include "../../../Layers/xrRender/ParticleEffectDef.cpp"

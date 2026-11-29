#pragma once

// Darwin vkd3d output revision. Bump when compiler patches or compile flags alter
// generated DXBC, so runtime and offline compilation reject older cache entries.
#define DARWIN_SHADER_COMPILER_REVISION 1u

XRCORE_API u32 getShaderSourceCrc32(const void* sourceData, u32 sourceSize, LPCSTR shaderPath);

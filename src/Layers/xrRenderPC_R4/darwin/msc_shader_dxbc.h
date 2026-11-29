#pragma once

#include "../../xrRenderDX10/darwin/dxbc_reflection.h"
#include "msc_shader_signature.h"

namespace xr_msc_shader
{
inline bool reflect_dxbc(const void* dxbc, size_t size, Signature& signature)
{
    ID3D11ShaderReflection* reflection = nullptr;
    if (FAILED(D3DReflect(dxbc, size, IID_PPV_ARGS(&reflection))) || !reflection)
        return false;
    const auto release = [](ID3D11ShaderReflection* object) { object->Release(); };
    std::unique_ptr<ID3D11ShaderReflection, decltype(release)> owner(reflection, release);
    if (!reflect<D3D11_SHADER_DESC, D3D11_SHADER_INPUT_BIND_DESC, D3D11_SHADER_BUFFER_DESC,
            D3D11_SHADER_VARIABLE_DESC>(*reflection, signature))
        return false;
    std::vector<xray::dxbc::InputParameter> inputs, outputs;
    if (FAILED(xray::dxbc::ReadInputSignature(dxbc, size, inputs)) ||
        FAILED(xray::dxbc::ReadOutputSignature(dxbc, size, outputs)))
        return false;
    for (const auto& p : inputs)
    {
        append_parameter(signature, true, p.name, p.index, p.mask, p.systemValue, p.componentType);
        signature.inputs.push_back({p.name, p.index, p.reg, p.mask, p.systemValue, p.componentType});
    }
    for (const auto& p : outputs)
    {
        append_parameter(signature, false, p.name, p.index, p.mask, p.systemValue, p.componentType);
        signature.outputs.push_back({p.name, p.index, p.reg, p.mask, p.systemValue, p.componentType});
    }
    std::sort(signature.declarations.begin(), signature.declarations.end());
    return true;
}
}

#pragma once

#include "msc_shader.h"
#include <algorithm>
#include <string>

namespace xr_msc_shader
{
inline void append_parameter(Signature& signature, bool input, std::string semantic,
    unsigned index, unsigned mask, unsigned system, unsigned component)
{
    for (char& ch : semantic)
        if (ch >= 'A' && ch <= 'Z')
            ch += 'a' - 'A';
    // DXBC leaves the system-value field of pixel-shader outputs (SV_Target,
    // SV_Depth*, SV_Coverage, SV_StencilRef: D3D_NAME_TARGET = 64 and up) unset;
    // DXIL annotates them. The semantic name already identifies them.
    if (!input && system >= 64)
        system = 0;
    signature.declarations.push_back((input ? "input/" : "output/") + semantic + "/" +
        std::to_string(index) + "/" + std::to_string(mask) + "/" + std::to_string(system) + "/" +
        std::to_string(component));
}

template <class Desc, class Input, class Buffer, class Variable, class Parameter = void, class Reflection>
bool reflect(Reflection& reflection, Signature& signature)
{
    Desc desc{};
    if (reflection.GetDesc(&desc) < 0)
        return false;
    auto append = [&](std::string name, auto... values) {
        ((name += "/" + std::to_string(static_cast<unsigned>(values))), ...);
        signature.declarations.push_back(std::move(name));
    };
    for (unsigned i = 0; i < desc.BoundResources; ++i)
    {
        Input resource{};
        if (reflection.GetResourceBindingDesc(i, &resource) < 0 || !resource.Name)
            return false;
        if constexpr (requires { resource.Space; })
            if (resource.Space != 0)
                return false;
        append(std::string("resource/") + resource.Name, resource.Type, resource.BindPoint,
            resource.BindCount, resource.Dimension, resource.ReturnType);
    }
    for (unsigned i = 0; i < desc.ConstantBuffers; ++i)
    {
        auto* buffer = reflection.GetConstantBufferByIndex(i);
        Buffer description{};
        if (!buffer || buffer->GetDesc(&description) < 0 || !description.Name)
            return false;
        const auto name = std::string("buffer/") + description.Name;
        append(name, description.Size, description.Type);
        for (unsigned v = 0; v < description.Variables; ++v)
        {
            Variable variable{};
            auto* entry = buffer->GetVariableByIndex(v);
            if (!entry || entry->GetDesc(&variable) < 0 || !variable.Name)
                return false;
            append(name + "/" + variable.Name, variable.StartOffset, variable.Size);
        }
    }
    if constexpr (!std::is_void_v<Parameter>)
    {
      auto parameters = [&](bool input, unsigned count) {
        for (unsigned i = 0; i < count; ++i)
        {
            Parameter p{};
            const auto hr = input ? reflection.GetInputParameterDesc(i, &p) : reflection.GetOutputParameterDesc(i, &p);
            if (hr < 0 || !p.SemanticName)
                return false;
            append_parameter(signature, input, p.SemanticName, p.SemanticIndex, p.Mask, p.SystemValueType, p.ComponentType);
        }
        return true;
      };
      if (!parameters(true, desc.InputParameters) || !parameters(false, desc.OutputParameters))
          return false;
    }
    return true;
}
}

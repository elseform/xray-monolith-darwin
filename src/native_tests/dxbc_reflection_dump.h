#pragma once
#ifdef WP5F_REFERENCE
#include <d3d11shader.h>
#include <d3dcompiler.h>
#else
#include "dxbc_reflection.h"
#endif
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <vector>

inline void require(bool ok, const char* message)
{ if (!ok) throw std::runtime_error(message); }
inline std::string hex(const void* data, size_t size)
{
    std::ostringstream s;
    const auto* p = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < size; ++i) s << std::hex << std::setfill('0') << std::setw(2) << unsigned(p[i]);
    return s.str();
}
inline std::string name(const char* p) { return p ? hex(p, std::char_traits<char>::length(p)) : "-"; }
inline std::vector<unsigned char> readBlob(const char* path)
{
    std::ifstream f(path, std::ios::binary);
    require(bool(f), "cannot read shader blob");
    return {std::istreambuf_iterator<char>(f), {}};
}
// One deterministic row per descriptor. The reference executable uses only
// Microsoft's exported functions; the native executable exercises R4's COM
// surface and independently inspects the provider's returned signature blob.
inline void dumpBlob(const char* path, std::ostream& out)
{
    auto bytes = readBlob(path);
    ID3D11ShaderReflection* raw = nullptr;
    constexpr GUID iid{0x8d536ca1,0x0cca,0x4956,{0xa8,0x37,0x78,0x69,0x63,0x75,0x55,0x84}};
    require(SUCCEEDED(D3DReflect(bytes.data(), bytes.size(), iid, reinterpret_cast<void**>(&raw))) && raw, "D3DReflect failed");
    struct Owner { ID3D11ShaderReflection* p; ~Owner() { p->Release(); } } owner{raw};
    D3D11_SHADER_DESC sd{};
    require(SUCCEEDED(raw->GetDesc(&sd)), "shader GetDesc failed");
    out << "SHADER " << sd.Version << ' ' << sd.Flags << ' ' << sd.ConstantBuffers << ' ' << sd.BoundResources << ' ' << sd.InputParameters << '\n';
    for (UINT i = 0; i < sd.ConstantBuffers; ++i)
    {
        auto* cb = raw->GetConstantBufferByIndex(i); require(cb, "null constant buffer");
        D3D11_SHADER_BUFFER_DESC bd{}; require(SUCCEEDED(cb->GetDesc(&bd)), "buffer GetDesc failed");
        out << "BUFFER " << i << ' ' << name(bd.Name) << ' ' << bd.Type << ' ' << bd.Size << ' ' << bd.uFlags << ' ' << bd.Variables << '\n';
        for (UINT j = 0; j < bd.Variables; ++j)
        {
            auto* var = cb->GetVariableByIndex(j); require(var, "null variable");
            D3D11_SHADER_VARIABLE_DESC vd{}; require(SUCCEEDED(var->GetDesc(&vd)), "variable GetDesc failed");
            auto* type = var->GetType(); require(type, "null type");
            D3D11_SHADER_TYPE_DESC td{}; require(SUCCEEDED(type->GetDesc(&td)), "type GetDesc failed");
            out << "VARIABLE " << i << ' ' << j << ' ' << name(vd.Name) << ' ' << vd.StartOffset << ' ' << vd.Size << ' ' << vd.uFlags
                << ' ' << vd.StartTexture << ' ' << vd.TextureSize << ' ' << vd.StartSampler << ' ' << vd.SamplerSize << ' '
                << (vd.DefaultValue ? hex(vd.DefaultValue, vd.Size) : "-") << '\n';
            out << "TYPE " << i << ' ' << j << ' ' << td.Class << ' ' << td.Type << ' ' << td.Rows << ' ' << td.Columns
                << ' ' << td.Elements << ' ' << td.Members << ' ' << td.Offset << ' ' << name(td.Name) << '\n';
        }
    }
    for (UINT i = 0; i < sd.BoundResources; ++i)
    {
        D3D11_SHADER_INPUT_BIND_DESC d{}; require(SUCCEEDED(raw->GetResourceBindingDesc(i, &d)), "resource GetDesc failed");
        out << "RESOURCE " << i << ' ' << name(d.Name) << ' ' << d.Type << ' ' << d.BindPoint << ' ' << d.BindCount
            << ' ' << d.uFlags << ' ' << d.ReturnType << ' ' << d.Dimension << ' ' << d.NumSamples << '\n';
    }
#ifdef WP5F_REFERENCE
    for (UINT i = 0; i < sd.InputParameters; ++i)
    {
        D3D11_SIGNATURE_PARAMETER_DESC d{};
        require(SUCCEEDED(raw->GetInputParameterDesc(i, &d)), "input GetDesc failed");
        out << "INPUT " << i << ' ' << name(d.SemanticName) << ' ' << d.SemanticIndex << ' ' << d.SystemValueType << ' ' << d.ComponentType
            << ' ' << d.Register << ' ' << unsigned(d.Mask) << ' ' << unsigned(d.ReadWriteMask) << ' ' << d.Stream << ' ' << d.MinPrecision << '\n';
    }
#else
    std::vector<xray::dxbc::InputParameter> inputs;
    require(SUCCEEDED(xray::dxbc::ReadInputSignature(bytes.data(), bytes.size(), inputs)), "signature parse failed");
    for (size_t i = 0; i < inputs.size(); ++i)
    {
        const auto& d = inputs[i];
        out << "INPUT " << i << ' ' << name(d.name.c_str()) << ' ' << d.index << ' ' << d.systemValue << ' ' << d.componentType
            << ' ' << d.reg << ' ' << d.mask << ' ' << d.readWriteMask << ' ' << d.stream << ' ' << d.minPrecision << '\n';
    }
#endif
    ID3DBlob* blob = nullptr;
    require(SUCCEEDED(D3DGetInputSignatureBlob(bytes.data(), bytes.size(), &blob)) && blob, "signature extraction failed");
    out << "SIGNATURE_BLOB " << hex(blob->GetBufferPointer(), blob->GetBufferSize()) << '\n';
#ifndef WP5F_REFERENCE
    require(SUCCEEDED(xray::dxbc::ReadInputSignature(blob->GetBufferPointer(), blob->GetBufferSize(), inputs)), "standalone signature parse failed");
    require(inputs.size() == sd.InputParameters, "standalone signature count differs");
#endif
    blob->Release();
}

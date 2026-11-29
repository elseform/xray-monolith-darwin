#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace xr_msc_shader
{
enum class BindingType { Texture, ConstantBuffer, Sampler };

struct Binding
{
    BindingType type;
    unsigned slot;
    unsigned offset;
};

struct Attribute
{
    std::string semantic;
    unsigned index;
};

// One DXBC signature element, as the translated draw lays it out.
struct Element
{
    std::string name;
    unsigned index = 0, reg = 0, mask = 0, system = 0, component = 0;
    // Vertex outputs: components the native shader never writes.
    unsigned unwritten = 0;
};

// Reflection data shared by DXBC and DXIL. Compare declarations by name and
// type because the compilers can assign different signature registers.
// The elements keep DXBC registers for pixel-input linking.
struct Signature
{
    std::vector<std::string> declarations;
    std::vector<Element> inputs, outputs;
    bool operator==(const Signature& other) const { return declarations == other.declarations; }
};

struct Stage
{
    std::string key;
    std::string name;
    // The shader's own entry, the DXBC it replaces and the cache holding its
    // preprocessed source, for a pixel variant linked to a vertex shader.
    std::string entry;
    std::string cache;
    Signature signature;
    std::vector<uint8_t> library;
    std::vector<Binding> bindings;
    std::vector<Attribute> attributes;
    unsigned table_size = 0;
    // Pixel stage: bit i is set when the shader writes SV_Target i.
    unsigned outputs = 0;
    // Vertex stage: reads SV_VertexID or SV_InstanceID through draw parameters.
    bool draw_params = false;
    // A compile that worked but could not apply a front-end rule.
    std::string warning;
    // Built by this call rather than read from the cache.
    bool built = false;
};

struct Macro
{
    const char* name;
    const char* value;
};

using ReadInclude = bool (*)(const char* name, std::vector<char>& output);

std::unique_ptr<Stage> compile(const char* name, bool vertex, const char* entry,
    std::span<const char> source, std::span<const Macro> defines, ReadInclude read_include,
    const char* cache_directory, const Signature& dxbc, std::string& error);

// compile() for a shader whose translated form is `dxbc`. R4 shader creation
// and the startup shader compile both use it, so they share cache entries.
std::unique_ptr<Stage> prepare(const char* name, bool vertex, const char* entry,
    std::span<const char> source, std::span<const Macro> defines, ReadInclude read_include,
    const char* cache_directory, std::span<const uint8_t> dxbc, std::string& error);

// Deletes cache entries whose file time is older than `days`. Every read or
// write of an entry updates its time. Returns the number deleted.
size_t prune(const char* cache_directory, int days);

// A variant of `pixel` that reads its inputs from `vertex` by register, as
// D3D11 does. Use it when needs_link (msc_shader_link.h) is true.
std::unique_ptr<Stage> link(const Stage& vertex, const Stage& pixel, std::string& error);

// A variant of `vertex` that exposes only `available_semantics` in [[stage_in]]
// and supplies D3D11 zero/default values for omitted vertex inputs.
std::unique_ptr<Stage> link_vertex(const Stage& vertex, std::span<const std::string> available_semantics,
    std::string& error);
}

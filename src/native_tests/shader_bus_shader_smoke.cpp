// native port: compile a real HLSL fixture with the runtime compiler and inspect its DXBC.
#include "dxbc_reflection_dump.h"
#include <vkd3d_shader.h>
#include <cstring>

int main(int argc, char** argv)
{
    try
    {
        require(argc == 2 || argc == 3, "usage: shader smoke <source> [dxbc output]");
        auto source = readBlob(argv[1]);
        vkd3d_shader_hlsl_source_info hlsl{};
        hlsl.type = VKD3D_SHADER_STRUCTURE_TYPE_HLSL_SOURCE_INFO;
        hlsl.entry_point = "main";
        const std::string source_name(argv[1]);
        hlsl.profile = source_name.size() >= 3 && source_name.substr(source_name.size() - 3) == ".vs"
            ? "vs_5_0" : "ps_5_0";
        const vkd3d_shader_compile_option options[] = {
            {VKD3D_SHADER_COMPILE_OPTION_API_VERSION, VKD3D_SHADER_API_VERSION_2_1},
            {VKD3D_SHADER_COMPILE_OPTION_BACKWARD_COMPATIBILITY,
                VKD3D_SHADER_COMPILE_OPTION_BACKCOMPAT_MAP_SEMANTIC_NAMES |
                VKD3D_SHADER_COMPILE_OPTION_CONST_GLOBAL_UNIFORMS |
                VKD3D_SHADER_COMPILE_OPTION_BACKCOMPAT_ALLOW_HALF_GLOBALS},
            {VKD3D_SHADER_COMPILE_OPTION_PACK_MATRIX_ORDER, VKD3D_SHADER_COMPILE_OPTION_PACK_MATRIX_ROW_MAJOR},
            {VKD3D_SHADER_COMPILE_OPTION_STRIP_DEBUG, 1}
        };
        vkd3d_shader_compile_info info{};
        info.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO;
        info.next = &hlsl;
        info.source = {source.data(), source.size()};
        info.source_type = VKD3D_SHADER_SOURCE_HLSL;
        info.target_type = VKD3D_SHADER_TARGET_DXBC_TPF;
        info.options = options;
        info.option_count = sizeof(options) / sizeof(options[0]);
        info.log_level = VKD3D_SHADER_LOG_WARNING;
        info.source_name = argv[1];
        vkd3d_shader_code code{};
        char* messages = nullptr;
        int result = vkd3d_shader_compile(&info, &code, &messages);
        if (messages) { std::cerr << messages; vkd3d_shader_free_messages(messages); }
        struct CodeOwner { vkd3d_shader_code* code; ~CodeOwner() { vkd3d_shader_free_shader_code(code); } } code_owner{&code};
        require(result == VKD3D_OK, "HLSL compilation failed");
        ID3D11ShaderReflection* raw = nullptr;
        constexpr GUID iid{0x8d536ca1,0x0cca,0x4956,{0xa8,0x37,0x78,0x69,0x63,0x75,0x55,0x84}};
        require(SUCCEEDED(D3DReflect(code.code, code.size, iid, reinterpret_cast<void**>(&raw))) && raw,
            "compiled shader reflection failed");
        struct ReflectionOwner { ID3D11ShaderReflection* p; ~ReflectionOwner() { p->Release(); } } reflection_owner{raw};
        D3D11_SHADER_DESC shader{};
        require(SUCCEEDED(raw->GetDesc(&shader)) && shader.ConstantBuffers == 1 && shader.BoundResources == 3,
            "shader resource count");
        auto* cb = raw->GetConstantBufferByIndex(0);
        D3D11_SHADER_BUFFER_DESC buffer{};
        require(cb && SUCCEEDED(cb->GetDesc(&buffer)) && buffer.Size == 192 && buffer.Variables == 7,
            "constant buffer layout");
        struct Expected { const char* name; UINT offset, size, cls, type, rows, columns, elements; };
        const Expected expected[] = {
            {"bus_scalar", 0, 4, D3D_SVC_SCALAR, D3D_SVT_FLOAT, 1, 1, 0},
            {"bus_pair", 16, 24, D3D_SVC_VECTOR, D3D_SVT_FLOAT, 1, 2, 2},
            {"bus_rows", 48, 32, D3D_SVC_VECTOR, D3D_SVT_FLOAT, 1, 4, 2},
            {"bus_matrix", 80, 48, D3D_SVC_MATRIX_ROWS, D3D_SVT_FLOAT, 3, 4, 0},
            {"bus_unsigned", 128, 32, D3D_SVC_VECTOR, D3D_SVT_UINT, 1, 4, 2},
            {"bus_obj_hotness", 160, 16, D3D_SVC_VECTOR, D3D_SVT_FLOAT, 1, 4, 0},
            {"shader_param_1", 176, 16, D3D_SVC_VECTOR, D3D_SVT_FLOAT, 1, 4, 0}
        };
        for (UINT i = 0; i < buffer.Variables; ++i)
        {
            const auto& e = expected[i];
            auto* variable = cb->GetVariableByIndex(i);
            D3D11_SHADER_VARIABLE_DESC v{};
            D3D11_SHADER_TYPE_DESC t{};
            require(variable && SUCCEEDED(variable->GetDesc(&v)) && SUCCEEDED(variable->GetType()->GetDesc(&t)),
                "constant reflection");
            require(!std::strcmp(v.Name, e.name) && v.StartOffset == e.offset && v.Size == e.size,
                "constant byte layout");
            require(t.Class == e.cls && t.Type == e.type && t.Rows == e.rows && t.Columns == e.columns && t.Elements == e.elements,
                "constant type layout");
        }
        if (argc == 3)
        {
            std::ofstream out(argv[2], std::ios::binary);
            require(bool(out), "open DXBC output");
            out.write(static_cast<const char*>(code.code), code.size);
            require(bool(out), "write DXBC output");
        }
        std::cout << "Shader bus scalar/array/matrix/uint/object/legacy layouts passed\n";
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}

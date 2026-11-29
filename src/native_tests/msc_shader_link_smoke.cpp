// Pixel-input linking: a later component of a register the vertex shader wrote
// stays linked; packed .xy does not supply .zw.
#include "msc_shader_link.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(cond))                                                                                                   \
        {                                                                                                              \
            std::fprintf(stderr, "FAIL: %s (%s:%d)\n", #cond, __FILE__, __LINE__);                                     \
            std::exit(1);                                                                                              \
        }                                                                                                              \
    } while (0)

using xr_msc_shader::Element;
using xr_msc_shader::link_detail::fit;
using xr_msc_shader::link_entry;
using xr_msc_shader::link_vertex_entry;
using xr_msc_shader::needs_link;

namespace
{
Element element(const char* name, unsigned reg, unsigned mask, unsigned system = 0)
{
    return {name, 0, reg, mask, system, 0};
}

// clang -ast-dump shape parse_ast expects: two characters per depth, then -Kind.
std::string pixel_ast(std::string_view field, std::string_view type, std::string_view semantic)
{
    return std::string("TranslationUnitDecl 0x0 <<invalid sloc>>\n") +
        "|-CXXRecordDecl 0x1 <col:1> col:1 struct vf definition\n" +
        "| |-FieldDecl 0x2 <col:1> col:1 hpos 'float4':'vector<float, 4>'\n" +
        "| | `-SemanticDecl 0x3 <col:1> col:1 \"SV_Position\"\n" +
        "| `-FieldDecl 0x4 <col:1> col:1 " + std::string(field) + " '" + std::string(type) + "':'vector<float, 4>'\n" +
        "|   `-SemanticDecl 0x5 <col:1> col:1 \"" + std::string(semantic) + "\"\n" +
        "`-FunctionDecl 0x6 <col:1> col:1 main 'float4 (vf)'\n" +
        "  |-ParmVarDecl 0x7 <col:1> col:1 I 'vf':'struct vf'\n" +
        "  `-CompoundStmt 0x8 <col:1>\n";
}

std::string linked(const std::vector<Element>& inputs, const std::vector<Element>& sources, std::string_view field,
    std::string_view type, std::string_view semantic)
{
    std::string result, error;
    if (!link_entry(pixel_ast(field, type, semantic), "main", inputs, sources, result, error))
    {
        std::fprintf(stderr, "FAIL: link_entry: %s\n", error.c_str());
        std::exit(1);
    }
    return result;
}
}

int main()
{
    const auto vs_extra = element("SSS_EXTRA", 5, 0xF);
    const auto ps_extra = element("SSS_EXTRA", 5, 0xC);
    CHECK(needs_link({ps_extra}, {vs_extra}));
    CHECK(!needs_link({element("SSS_EXTRA", 5, 0xF)}, {vs_extra}));

    CHECK(fit("i.i0", 0, 4, 0xC, "float4") == "(float4)i.i0.xyzw");
    CHECK(fit("i.i0", 0, 4, 0x4, "float4") == "(float4)i.i0.xyzw");
    CHECK(fit("i.i0", 0, 4, 0x8, "float") == "(float)i.i0.w");
    CHECK(fit("i.i0", 0, 3, 0x2, "float3") == "(float3)i.i0.xyz");
    CHECK(fit("i.i0", 0, 4, 0xC, "float2") == "(float2)i.i0.zw");
    CHECK(fit("i.i0", 2, 2, 0xF, "float4") == "(float4)float4(0, 0, i.i0.x, i.i0.y)");

    const auto position = element("SV_POSITION", 0, 0xF, 1);
    const auto wrapper = linked({position, ps_extra}, {vs_extra}, "extra", "float4", "SSS_EXTRA");
    CHECK(wrapper.find("float4 i1 : SSS_EXTRA0;") != std::string::npos);
    CHECK(wrapper.find("a0.extra = (float4)i.i1.xyzw;") != std::string::npos);
    CHECK(wrapper.find("straddles") == std::string::npos);

    const auto packed_xy = element("TEXCOORD", 3, 0x3);
    const auto ps_zw = element("TEXCOORD", 3, 0xC);
    CHECK(needs_link({ps_zw}, {packed_xy}));
    const auto zeroed = linked({position, ps_zw}, {packed_xy}, "extra", "float2", "TEXCOORD");
    CHECK(zeroed.find("(float2)0") != std::string::npos);
    CHECK(zeroed.find("i.i1.zw") == std::string::npos);

    std::printf("msc shader link: straddling interpolants passed\n");

    const std::string vs_ast = std::string("TranslationUnitDecl 0x0 <<invalid sloc>>\n") +
        "|-CXXRecordDecl 0x1 <col:1> col:1 struct v_aref definition\n" +
        "| |-FieldDecl 0x2 <col:1> col:1 P 'float4':'vector<float, 4>'\n" +
        "| | `-SemanticDecl 0x3 <col:1> col:1 \"POSITION\"\n" +
        "| |-FieldDecl 0x4 <col:1> col:1 Nh 'float4':'vector<float, 4>'\n" +
        "| | `-SemanticDecl 0x5 <col:1> col:1 \"NORMAL\"\n" +
        "| `-FieldDecl 0x6 <col:1> col:1 tc 'float2':'vector<float, 2>'\n" +
        "|   `-SemanticDecl 0x7 <col:1> col:1 \"TEXCOORD0\"\n" +
        "`-FunctionDecl 0x8 <col:1> col:1 main 'v2p (v_aref, uint)'\n" +
        "  |-ParmVarDecl 0x9 <col:1> col:1 I 'v_aref':'struct v_aref'\n" +
        "  |-ParmVarDecl 0xa <col:1> col:1 vid 'uint':'unsigned int'\n" +
        "  | `-SemanticDecl 0xb <col:1> col:1 \"SV_VertexID\"\n" +
        "  `-CompoundStmt 0xc <col:1>\n";
    std::string vwrapper, verror;
    CHECK(link_vertex_entry(vs_ast, "main", {"position0", "texcoord0"}, vwrapper, verror));
    CHECK(vwrapper.find("float4 i0 : POSITION;") != std::string::npos);
    CHECK(vwrapper.find("float2 i1 : TEXCOORD0;") != std::string::npos);
    CHECK(vwrapper.find("uint i2 : SV_VertexID;") != std::string::npos);
    CHECK(vwrapper.find("NORMAL") == std::string::npos);
    CHECK(vwrapper.find("a0.Nh = (float4)float4(0, 0, 0, 1);") != std::string::npos);
    CHECK(vwrapper.find("return main(a0, a1);") != std::string::npos);

    std::string vwrapper_all_omitted;
    CHECK(link_vertex_entry(vs_ast, "main", {"position0"}, vwrapper_all_omitted, verror));
    CHECK(vwrapper_all_omitted.find("a0.tc = (float2)0;") != std::string::npos);

    std::printf("msc shader link: vertex input linking passed\n");
    return 0;
}

#pragma once

// Pixel-shader entry generation for the native path. D3D11 hardware links a
// pixel input to the vertex output in the same register and reads an
// unwritten register as (0, 0, 0, 1); Metal links by name and refuses a fragment input
// the vertex function does not write. The generated entry reads each input the
// D3D11 way and calls the shader's own entry, so the installed source is not
// edited. It also takes each input semantic once, which DXC requires and fxc
// does not. The entry's types come from DXC's AST of the preprocessed source.

#include "msc_shader.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace xr_msc_shader
{
namespace link_detail
{
inline std::string upper(std::string_view text)
{
    std::string result(text);
    for (char& ch : result)
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return result;
}

inline unsigned first_component(unsigned mask) { return std::countr_zero((mask & 15u) | 16u); }
inline unsigned width(unsigned mask)
{
    mask &= 15u;
    return mask ? 32 - std::countl_zero(mask) - first_component(mask) : 0;
}

// "TEXCOORD5" -> TEXCOORD, 5; "COLOR" -> COLOR, 0.
inline std::pair<std::string, unsigned> split_semantic(std::string_view text)
{
    size_t end = text.size();
    while (end && std::isdigit(static_cast<unsigned char>(text[end - 1])))
        --end;
    unsigned index = 0;
    for (size_t i = end; i < text.size(); ++i)
        index = index * 10 + unsigned(text[i] - '0');
    return {upper(text.substr(0, end)), index};
}

inline bool system_semantic(std::string_view name) { return upper(name.substr(0, 3)) == "SV_"; }

struct Node
{
    std::string kind, text;
    std::vector<size_t> children;
};

// clang's -ast-dump tree: each line is "<prefix>-Kind text", where the prefix
// is two characters per depth level.
inline std::vector<Node> parse_ast(std::string_view ast)
{
    std::vector<Node> nodes;
    std::vector<size_t> stack;
    while (!ast.empty())
    {
        const size_t end = std::min(ast.find('\n'), ast.size());
        std::string_view line = ast.substr(0, end);
        ast.remove_prefix(std::min(end + 1, ast.size()));
        size_t i = 0;
        while (i < line.size() && (line[i] == ' ' || line[i] == '|' || line[i] == '`'))
            ++i;
        size_t depth = 0;
        if (i < line.size() && line[i] == '-' && i > 0)
        {
            depth = (i + 1) / 2;
            ++i;
        }
        else if (i != 0 || line.empty() || !std::isalpha(static_cast<unsigned char>(line[0])))
            continue;
        const size_t space = std::min(line.find(' ', i), line.size());
        Node node{std::string(line.substr(i, space - i)), std::string(line.substr(std::min(space + 1, line.size()))), {}};
        stack.resize(std::min(stack.size(), depth));
        if (depth && stack.size() == depth)
            nodes[stack.back()].children.push_back(nodes.size());
        else if (depth)
            continue;
        stack.push_back(nodes.size());
        nodes.push_back(std::move(node));
    }
    return nodes;
}

// "0x.. <range> col:9 referenced name 'float2':'vector<float, 2>'" -> name, float2.
inline bool name_and_type(std::string_view text, std::string& name, std::string& type)
{
    const size_t quote = text.find('\'');
    if (quote == std::string_view::npos)
        return false;
    const size_t close = text.find('\'', quote + 1);
    if (close == std::string_view::npos)
        return false;
    type = std::string(text.substr(quote + 1, close - quote - 1));
    std::string_view head = text.substr(0, quote);
    while (!head.empty() && head.back() == ' ')
        head.remove_suffix(1);
    const size_t space = head.rfind(' ');
    name = std::string(head.substr(space == std::string_view::npos ? 0 : space + 1));
    return !name.empty();
}

inline std::string quoted(std::string_view text)
{
    const size_t open = text.find('"');
    const size_t close = open == std::string_view::npos ? open : text.find('"', open + 1);
    return close == std::string_view::npos ? std::string() : std::string(text.substr(open + 1, close - open - 1));
}

struct Leaf
{
    std::string type, semantic, modifiers;
};

inline bool leaf(const std::vector<Node>& nodes, const Node& node, Leaf& result)
{
    std::string name;
    if (!name_and_type(node.text, name, result.type))
        return false;
    for (size_t child : node.children)
    {
        const auto& kind = nodes[child].kind;
        if (kind == "SemanticDecl")
            result.semantic = quoted(nodes[child].text);
        else if (kind == "HLSLNoInterpolationAttr")
            result.modifiers += "nointerpolation ";
        else if (kind == "HLSLLinearAttr")
            result.modifiers += "linear ";
        else if (kind == "HLSLCentroidAttr")
            result.modifiers += "centroid ";
        else if (kind == "HLSLNoPerspectiveAttr")
            result.modifiers += "noperspective ";
        else if (kind == "HLSLSampleAttr")
            result.modifiers += "sample ";
    }
    return true;
}

// The value of an element nothing writes: (0, 0, 0, 1), the input assembler's
// default. The Windows reference (NVIDIA L4) reads 0 where a shader divides
// by an unwritten .w; Metal and DXC give NaN for 0 / 0.
inline std::string unwritten_value(const std::string& type)
{
    if (!type.empty() && type.back() == '4' && type.find('[') == std::string::npos && type.find('x') == std::string::npos)
        return "(" + type + ")float4(0, 0, 0, 1)";
    return "(" + type + ")0";
}

inline unsigned type_width(const std::string& type)
{
    if (!type.empty() && type.find('[') == std::string::npos && type.find('x') == std::string::npos &&
        type.back() >= '1' && type.back() <= '4')
        return unsigned(type.back() - '0');
    return 1;
}

// Register component of the AST value's .x: a trimmed float4 still starts at 0 so
// .z stays .z, while a packed float2 in .zw starts at 2.
inline unsigned type_first(unsigned mask, unsigned needed)
{
    const unsigned mask_first = first_component(mask);
    const unsigned mask_width = width(mask);
    if (needed >= mask_width && mask_first + mask_width <= needed)
        return 0;
    if (needed >= mask_width)
        return mask_first + mask_width - needed;
    return mask_first;
}

// PS AST value of `type` from a Metal input that occupies register components
// [source_first, source_first + source_count). Unwritten components are 0, .w is 1.
inline std::string fit(const std::string& source, unsigned source_first, unsigned source_count, unsigned mask,
    const std::string& type)
{
    static constexpr char components[] = "xyzw";
    const unsigned needed = type_width(type);
    const unsigned first = type_first(mask, needed);
    auto at = [&](unsigned reg) -> std::string {
        if (reg >= source_first && (reg - source_first) < source_count)
            return source_count == 1 ? source : source + "." + components[reg - source_first];
        return reg == 3 ? "1" : "0";
    };
    if (needed == 1)
        return "(" + type + ")" + at(first);
    if (first >= source_first && first + needed <= source_first + source_count)
        return "(" + type + ")" + source + "." + std::string(components + (first - source_first), needed);
    std::string value = "(" + type + ")float" + std::to_string(needed) + "(";
    for (unsigned i = 0; i < needed; ++i)
        value += (i ? ", " : "") + at(first + i);
    return value + ")";
}

// The single top-level definition of `entry`.
inline const Node* find_function(const std::vector<Node>& nodes, std::string_view entry, std::string& error)
{
    const Node* function = nullptr;
    for (size_t child : nodes[0].children)
    {
        const auto& node = nodes[child];
        std::string name, type;
        if (node.kind != "FunctionDecl" || !name_and_type(node.text, name, type) || name != entry)
            continue;
        const bool body = std::any_of(node.children.begin(), node.children.end(),
            [&](size_t c) { return nodes[c].kind == "CompoundStmt"; });
        if (!body)
            continue;
        if (function)
            return error = "entry is overloaded", nullptr;
        function = &node;
    }
    if (!function)
        error = "entry not found in AST";
    return function;
}

inline const Node* find_record(const std::vector<Node>& nodes, std::string type)
{
    if (type.rfind("struct ", 0) == 0)
        type.erase(0, 7);
    for (size_t child : nodes[0].children)
    {
        const auto& node = nodes[child];
        if (node.kind == "CXXRecordDecl" && node.text.find(" definition") != std::string::npos &&
            node.text.find(" struct " + type + " ") != std::string::npos)
            return &node;
    }
    return nullptr;
}

inline std::string plain_type(std::string type)
{
    if (const auto at = type.find(" &"); at != std::string::npos)
        type.resize(at);
    if (type.rfind("struct ", 0) == 0)
        type.erase(0, 7);
    return type;
}

inline bool vector_or_scalar(const std::string& type)
{
    return type.find('[') == std::string::npos && type.find("matrix") == std::string::npos &&
        !(type.size() > 3 && type[type.size() - 2] == 'x');
}

inline std::string canonical_semantic(std::string_view text)
{
    const auto [base, index] = split_semantic(text);
    return base + std::to_string(index);
}
}

// Pixel inputs and the elements that feed them, matched by register and
// first component. Returns false when D3D11 and Metal already agree: every
// non-system input has a source with the same semantic and mask. A pixel
// input that starts later in a written register still needs a wrapper.
inline bool needs_link(const std::vector<Element>& inputs, const std::vector<Element>& sources)
{
    using namespace link_detail;
    for (const auto& input : inputs)
    {
        if (input.system || system_semantic(input.name))
            continue;
        const auto found = std::find_if(sources.begin(), sources.end(), [&](const Element& source) {
            return source.reg == input.reg && first_component(source.mask) == first_component(input.mask);
        });
        if (found == sources.end() || upper(found->name) != upper(input.name) || found->index != input.index ||
            width(found->mask) != width(input.mask))
            return true;
    }
    return false;
}

// Builds entry `xr_link_main` around `entry`. `inputs` is the pixel shader's
// DXBC input signature, `sources` the elements that write those registers:
// the vertex outputs, or `inputs` itself to only merge repeated semantics.
inline bool link_entry(std::string_view ast, std::string_view entry, const std::vector<Element>& inputs,
    const std::vector<Element>& sources, std::string& result, std::string& error)
{
    using namespace link_detail;
    const auto nodes = parse_ast(ast);
    if (nodes.empty())
        return error = "no AST", false;
    const Node* function = find_function(nodes, entry, error);
    if (!function)
        return false;
    auto record = [&](const std::string& type) { return find_record(nodes, type); };

    std::string name, signature;
    name_and_type(function->text, name, signature);
    const std::string return_type = signature.substr(0, signature.find(" ("));
    std::string return_semantic;
    for (size_t child : function->children)
        if (nodes[child].kind == "SemanticDecl")
            return_semantic = quoted(nodes[child].text);

    // Inputs keyed by semantic; one entry field per DXBC element.
    struct Field
    {
        const Element* element;
        std::string declaration, value;
        // The declared input: upper-case semantic with its index, name, width.
        std::string semantic, id;
        unsigned first = 0, count = 0;
    };
    std::vector<Field> fields;
    auto field_for = [&](const Leaf& item, std::string& value) -> bool {
        const auto [semantic, index] = split_semantic(item.semantic);
        const auto element = std::find_if(inputs.begin(), inputs.end(), [&](const Element& e) {
            return upper(e.name) == semantic && e.index == index;
        });
        if (element == inputs.end())
            // DXC dropped an input the shader never reads; any value will do.
            return value = "(" + item.type + ")0", true;
        if (item.type.find('[') != std::string::npos || item.type.find("matrix") != std::string::npos ||
            (item.type.size() > 3 && item.type[item.type.size() - 2] == 'x'))
            return error = "array or matrix input " + item.semantic, false;
        auto existing = std::find_if(fields.begin(), fields.end(), [&](const Field& f) { return f.element == &*element; });
        if (existing == fields.end())
        {
            Field created{};
            created.element = &*element;
            created.id = "i" + std::to_string(fields.size());
            const std::string& id = created.id;
            const unsigned needed = width(element->mask);
            if (element->system || system_semantic(element->name))
            {
                created.declaration = item.modifiers + item.type + " " + id + " : " + item.semantic + ";";
                created.value = "i." + id;
                created.semantic = semantic + std::to_string(index);
                created.first = first_component(element->mask);
                created.count = needed;
            }
            else
            {
                const auto source = std::find_if(sources.begin(), sources.end(), [&](const Element& s) {
                    return s.reg == element->reg && (s.mask & element->mask & 15u);
                });
                if (source == sources.end())
                    created.value = unwritten_value(item.type);
                else
                {
                    const unsigned count = width(source->mask);
                    const unsigned first = first_component(source->mask);
                    const char* base = source->component == 1 ? "uint" : source->component == 2 ? "int" : "float";
                    std::string modifiers = item.modifiers;
                    if (source->component == 1 || source->component == 2)
                        modifiers = "nointerpolation ";
                    // A system value keeps its own interpolation.
                    if (source->system || system_semantic(source->name))
                        modifiers.clear();
                    created.declaration = modifiers + base + (count > 1 ? std::to_string(count) : std::string()) + " " +
                        id + " : " + source->name + std::to_string(source->index) + ";";
                    created.value = fit("i." + id, first, count, element->mask, item.type);
                    created.semantic = upper(source->name) + std::to_string(source->index);
                    created.first = first;
                    created.count = count;
                }
            }
            // DXC takes each input semantic once. An ordinary pixel input in
            // the vertex SV_Position register and the pixel shader's own
            // SV_Position read the same register, so they share one input.
            const auto shared = created.semantic.empty() ? fields.end() :
                std::find_if(fields.begin(), fields.end(), [&](const Field& f) { return f.semantic == created.semantic; });
            if (shared != fields.end())
            {
                created.declaration.clear();
                created.value = fit("i." + shared->id, shared->first, shared->count, element->mask, item.type);
                created.semantic.clear();
            }
            fields.push_back(std::move(created));
            existing = std::prev(fields.end());
        }
        value = existing->value;
        if (value.rfind("i.", 0) == 0 && value.find('.', 2) == std::string::npos)
            value = "(" + item.type + ")" + value;
        return true;
    };

    std::string body, arguments, outputs;
    unsigned argument = 0;
    for (size_t child : function->children)
    {
        const auto& node = nodes[child];
        if (node.kind != "ParmVarDecl")
            continue;
        Leaf parameter;
        if (!leaf(nodes, node, parameter))
            return error = "unreadable entry parameter", false;
        bool out = false, inout = false;
        for (size_t c : node.children)
        {
            out |= nodes[c].kind == "HLSLOutAttr";
            inout |= nodes[c].kind == "HLSLInOutAttr";
            if (nodes[c].kind == "HLSLUniformAttr")
                return error = "uniform entry parameter", false;
        }
        const std::string id = "a" + std::to_string(argument++);
        arguments += (arguments.empty() ? "" : ", ") + id;
        if (inout)
            return error = "inout entry parameter", false;
        if (out)
        {
            std::string type = parameter.type;
            if (const auto at = type.find(" &"); at != std::string::npos)
                type.resize(at);
            outputs += ", out " + type + " " + id + (parameter.semantic.empty() ? "" : " : " + parameter.semantic);
            continue;
        }
        if (!parameter.semantic.empty())
        {
            std::string value;
            if (!field_for(parameter, value))
                return false;
            body += "    " + parameter.type + " " + id + " = " + value + ";\n";
            continue;
        }
        const Node* structure = record(parameter.type);
        if (!structure)
            return error = "entry parameter type " + parameter.type + " not found", false;
        body += "    " + parameter.type + " " + id + ";\n";
        for (size_t c : structure->children)
        {
            const auto& member = nodes[c];
            if (member.kind != "FieldDecl")
                continue;
            Leaf item;
            std::string member_name, member_type;
            if (!leaf(nodes, member, item) || !name_and_type(member.text, member_name, member_type))
                return error = "unreadable input field", false;
            if (item.semantic.empty())
                return error = "input field " + member_name + " has no semantic", false;
            std::string value;
            if (!field_for(item, value))
                return false;
            body += "    " + id + "." + member_name + " = " + value + ";\n";
        }
    }

    result = "\nstruct xr_link_input\n{\n";
    for (const auto& field : fields)
        if (!field.declaration.empty())
            result += "    " + field.declaration + "\n";
    result += "};\n" + return_type + " xr_link_main(xr_link_input i" + outputs + ")" +
        (return_semantic.empty() ? "" : " : " + return_semantic) + "\n{\n" + body + "    " +
        (return_type == "void" ? "" : "return ") + std::string(entry) + "(" + arguments + ");\n}\n";
    return true;
}
// Builds entry `xr_zero_main` around a vertex `entry`: it calls the entry
// and sets the output components the entry never writes to 0, and a fourth
// component to 1 (see unwritten_value). `outputs` is the entry's DXIL output
// signature with `unwritten` set. DXC leaves such outputs undefined.
inline bool zero_entry(std::string_view ast, std::string_view entry, const std::vector<Element>& outputs,
    std::string& result, std::string& error)
{
    using namespace link_detail;
    const auto nodes = parse_ast(ast);
    if (nodes.empty())
        return error = "no AST", false;
    const Node* function = find_function(nodes, entry, error);
    if (!function)
        return false;
    std::string name, signature;
    name_and_type(function->text, name, signature);
    const std::string return_type = plain_type(signature.substr(0, signature.find(" (")));
    std::string return_semantic;
    for (size_t child : function->children)
        if (nodes[child].kind == "SemanticDecl")
            return_semantic = quoted(nodes[child].text);

    std::string zeroes;
    auto zero = [&](const std::string& target, const std::string& type, const std::string& semantic) {
        if (semantic.empty() || !vector_or_scalar(type))
            return;
        const auto [base, index] = split_semantic(semantic);
        const auto element = std::find_if(outputs.begin(), outputs.end(),
            [&](const Element& e) { return upper(e.name) == base && e.index == index; });
        if (element == outputs.end())
            return;
        const unsigned never = element->unwritten & element->mask & 15u;
        if (!never)
            return;
        if (never == (element->mask & 15u))
        {
            zeroes += "    " + target + " = " + unwritten_value(type) + ";\n";
            return;
        }
        static constexpr char components[] = "xyzw";
        const unsigned first = first_component(element->mask);
        const unsigned count = width(element->mask);
        for (unsigned c = 0; c < count; ++c)
            if (never & (1u << (first + c)))
                zeroes += "    " + target + "." + components[c] + (c == 3 && count == 4 ? " = 1;\n" : " = 0;\n");
    };
    // A field without a semantic is a nested struct; its fields carry them.
    std::function<bool(const std::string&, const std::string&, const std::string&, unsigned)> zero_value =
        [&](const std::string& target, const std::string& type, const std::string& semantic, unsigned depth) -> bool {
        if (!semantic.empty())
            return zero(target, type, semantic), true;
        if (depth > 8)
            return error = "output type " + type + " nests too deep", false;
        const Node* structure = find_record(nodes, type);
        if (!structure && depth)
            return true;
        if (!structure)
            return error = "output type " + type + " not found", false;
        for (size_t c : structure->children)
        {
            const auto& member = nodes[c];
            if (member.kind != "FieldDecl")
                continue;
            Leaf item;
            std::string member_name, member_type;
            if (!leaf(nodes, member, item) || !name_and_type(member.text, member_name, member_type))
                return error = "unreadable output field", false;
            if (!zero_value(target + "." + member_name, plain_type(item.type), item.semantic, depth + 1))
                return false;
        }
        return true;
    };

    std::string parameters, arguments;
    unsigned argument = 0;
    for (size_t child : function->children)
    {
        const auto& node = nodes[child];
        if (node.kind != "ParmVarDecl")
            continue;
        Leaf parameter;
        if (!leaf(nodes, node, parameter))
            return error = "unreadable entry parameter", false;
        bool out = false;
        for (size_t c : node.children)
        {
            if (nodes[c].kind == "HLSLInOutAttr" || nodes[c].kind == "HLSLUniformAttr")
                return error = "inout or uniform entry parameter", false;
            out |= nodes[c].kind == "HLSLOutAttr";
        }
        const std::string id = "a" + std::to_string(argument++);
        const std::string type = plain_type(parameter.type);
        parameters += (parameters.empty() ? "" : ", ") + std::string(out ? "out " : parameter.modifiers) + type + " " +
            id + (parameter.semantic.empty() ? "" : " : " + parameter.semantic);
        arguments += (arguments.empty() ? "" : ", ") + id;
        if (out && !zero_value(id, type, parameter.semantic, 0))
            return false;
    }
    const bool returns = return_type != "void";
    if (returns && !zero_value("r", return_type, return_semantic, 0))
        return false;
    if (zeroes.empty())
        return error = "no unwritten output to zero", false;
    result = "\n" + return_type + " xr_zero_main(" + parameters + ")" +
        (return_semantic.empty() ? "" : " : " + return_semantic) + "\n{\n    " +
        (returns ? return_type + " r = " : "") + std::string(entry) + "(" + arguments + ");\n" + zeroes +
        (returns ? "    return r;\n" : "") + "}\n";
    return true;
}

// Builds entry `xr_vlink_main` around a vertex `entry`. Inputs whose normalized
// semantic (`POSITION0`, `NORMAL0`, ...) is in `available_semantics` remain in
// `[[stage_in]]`; omitted inputs are initialized to `(T)0` or
// `(T)float4(0, 0, 0, 1)`. System semantics (`SV_*`) are always kept.
inline bool link_vertex_entry(std::string_view ast, std::string_view entry,
    const std::vector<std::string>& available_semantics, std::string& result, std::string& error)
{
    using namespace link_detail;
    const auto nodes = parse_ast(ast);
    if (nodes.empty())
        return error = "no AST", false;
    const Node* function = find_function(nodes, entry, error);
    if (!function)
        return false;

    std::vector<std::string> available;
    available.reserve(available_semantics.size());
    for (const auto& s : available_semantics)
        available.push_back(canonical_semantic(s));
    std::sort(available.begin(), available.end());
    available.erase(std::unique(available.begin(), available.end()), available.end());

    std::string name, signature;
    name_and_type(function->text, name, signature);
    const std::string return_type = plain_type(signature.substr(0, signature.find(" (")));
    std::string return_semantic;
    for (size_t child : function->children)
        if (nodes[child].kind == "SemanticDecl")
            return_semantic = quoted(nodes[child].text);

    struct Field
    {
        std::string declaration, semantic, id, type;
    };
    std::vector<Field> fields;
    auto value_for = [&](const Leaf& item, std::string& value) -> bool {
        const std::string type = plain_type(item.type);
        if (!vector_or_scalar(type))
            return error = "array or matrix input " + item.semantic, false;
        const std::string semantic = canonical_semantic(item.semantic);
        const bool is_system = system_semantic(item.semantic);
        if (!is_system && !std::binary_search(available.begin(), available.end(), semantic))
        {
            value = unwritten_value(type);
            return true;
        }
        auto existing = std::find_if(fields.begin(), fields.end(),
            [&](const Field& f) { return f.semantic == semantic; });
        if (existing == fields.end())
        {
            Field created{};
            created.id = "i" + std::to_string(fields.size());
            created.semantic = semantic;
            created.type = type;
            created.declaration = item.modifiers + type + " " + created.id + " : " + item.semantic + ";";
            fields.push_back(std::move(created));
            existing = std::prev(fields.end());
        }
        value = existing->type == type ? ("i." + existing->id) : ("(" + type + ")i." + existing->id);
        return true;
    };

    std::string body, arguments, outputs;
    unsigned argument = 0;
    std::function<bool(const std::string&, const std::string&, unsigned)> fill_struct =
        [&](const std::string& target, const std::string& struct_type, unsigned depth) -> bool {
        if (depth > 8)
            return error = "input type " + struct_type + " nests too deep", false;
        const Node* structure = find_record(nodes, struct_type);
        if (!structure)
            return error = "entry parameter type " + struct_type + " not found", false;
        for (size_t c : structure->children)
        {
            const auto& member = nodes[c];
            if (member.kind != "FieldDecl")
                continue;
            Leaf item;
            std::string member_name, member_type;
            if (!leaf(nodes, member, item) || !name_and_type(member.text, member_name, member_type))
                return error = "unreadable input field", false;
            const std::string field_type = plain_type(item.type);
            if (item.semantic.empty())
            {
                if (!fill_struct(target + "." + member_name, field_type, depth + 1))
                    return false;
                continue;
            }
            std::string value;
            if (!value_for(item, value))
                return false;
            body += "    " + target + "." + member_name + " = " + value + ";\n";
        }
        return true;
    };

    for (size_t child : function->children)
    {
        const auto& node = nodes[child];
        if (node.kind != "ParmVarDecl")
            continue;
        Leaf parameter;
        if (!leaf(nodes, node, parameter))
            return error = "unreadable entry parameter", false;
        bool out = false, inout = false;
        for (size_t c : node.children)
        {
            out |= nodes[c].kind == "HLSLOutAttr";
            inout |= nodes[c].kind == "HLSLInOutAttr";
            if (nodes[c].kind == "HLSLUniformAttr")
                return error = "uniform entry parameter", false;
        }
        const std::string id = "a" + std::to_string(argument++);
        const std::string type = plain_type(parameter.type);
        arguments += (arguments.empty() ? "" : ", ") + id;
        if (inout)
            return error = "inout entry parameter", false;
        if (out)
        {
            outputs += ", out " + type + " " + id + (parameter.semantic.empty() ? "" : " : " + parameter.semantic);
            continue;
        }
        if (!parameter.semantic.empty())
        {
            std::string value;
            if (!value_for(parameter, value))
                return false;
            body += "    " + type + " " + id + " = " + value + ";\n";
            continue;
        }
        body += "    " + type + " " + id + ";\n";
        if (!fill_struct(id, type, 0))
            return false;
    }

    if (fields.empty())
    {
        const std::string params = outputs.empty() ? std::string() : outputs.substr(2);
        result = "\n" + return_type + " xr_vlink_main(" + params + ")" +
            (return_semantic.empty() ? "" : " : " + return_semantic) + "\n{\n" + body + "    " +
            (return_type == "void" ? "" : "return ") + std::string(entry) + "(" + arguments + ");\n}\n";
    }
    else
    {
        result = "\nstruct xr_vlink_input\n{\n";
        for (const auto& field : fields)
            result += "    " + field.declaration + "\n";
        result += "};\n" + return_type + " xr_vlink_main(xr_vlink_input i" + outputs + ")" +
            (return_semantic.empty() ? "" : " : " + return_semantic) + "\n{\n" + body + "    " +
            (return_type == "void" ? "" : "return ") + std::string(entry) + "(" + arguments + ");\n}\n";
    }
    return true;
}
}

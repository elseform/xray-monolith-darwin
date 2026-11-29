#pragma once

#include <luabind/iterator_policy.hpp>

namespace luabind::detail
{
// Lua callbacks may change the source container between iterator calls. Keep
// copies of the exported values in a Lua-owned table instead of C++ iterators.
struct snapshot_iterator_converter
{
    static int step(lua_State* L)
    {
        const int index = static_cast<int>(lua_tointeger(L, lua_upvalueindex(2)));
        lua_rawgeti(L, lua_upvalueindex(1), index);
        if (!lua_isnil(L, -1))
        {
            lua_pushinteger(L, index + 1);
            lua_replace(L, lua_upvalueindex(2));
        }
        return 1;
    }

    template<typename T>
    void apply(lua_State* L, const T& container)
    {
        lua_newtable(L);
        int index = 1;
        for (const auto& value : container)
        {
            convert_to_lua(L, value);
            lua_rawseti(L, -2, index++);
        }
        lua_pushinteger(L, 1);
        lua_pushcclosure(L, step, 2);
    }
};

struct snapshot_iterator_policy : conversion_policy<0>
{
    static void precall(lua_State*, const index_map&) {}
    static void postcall(lua_State*, const index_map&) {}

    template<typename T, Direction>
    struct generate_converter
    {
        typedef snapshot_iterator_converter type;
    };
};
}

namespace luabind
{
inline detail::policy_cons<detail::snapshot_iterator_policy> return_snapshot_iterator;
}

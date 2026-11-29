#pragma once

#include "../xrCore/DarwinEnv.h"

struct lua_State;

// Opt-in observation only: scopes borrow pointer values and never retain calls.
namespace ph_call_trace
{
inline bool enabled()
{
    static const bool value = darwin_env::debug();
    return value;
}

struct Frame;
inline thread_local Frame* current = nullptr;
inline thread_local lua_State* current_lua = nullptr;

class LuaScope
{
    lua_State* previous;
    bool tracing;
public:
    explicit LuaScope(lua_State* state) : previous(current_lua), tracing(enabled())
    {
        if (tracing)
            current_lua = state;
    }
    ~LuaScope()
    {
        if (tracing)
            current_lua = previous;
    }
    LuaScope(const LuaScope&) = delete;
    LuaScope& operator=(const LuaScope&) = delete;
};

struct Frame
{
    const void* call;
    const void* condition;
    const void* action;
    const char* phase;
    Frame* previous;
};

class Scope
{
    Frame frame;
    bool tracing;
public:
    Scope(const void* call, const void* condition, const void* action, const char* phase)
        : frame{call, condition, action, phase, current}, tracing(enabled())
    {
        if (tracing)
            current = &frame;
    }
    ~Scope()
    {
        if (tracing)
            current = frame.previous;
    }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

    void phase(const char* value) { frame.phase = value; }
};

// Reports before destruction, while a removing Lua callback is still on its stack.
void report_removal(const Frame& frame);

inline void removing(const void* call)
{
    for (const Frame* frame = current; frame; frame = frame->previous)
        if (frame->call == call)
            report_removal(*frame);
}
}

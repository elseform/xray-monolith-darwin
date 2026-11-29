// Busy Hands fault guard for luabind dispatch on Darwin.
//
// On Windows, luabind is built without C++ exception handling, so the
// catch (...) in the method dispatcher also catches access violations and the
// engine's lua_busy_hands_debug path can warn the player instead of crashing.
// On Darwin those faults arrive as SIGSEGV/SIGBUS. While the engine enables the
// guard, each luabind call runs under a recovery point; a fault inside the
// called C++ code returns to it, provided no Lua code ran since it was armed.
// Other faults keep their normal crash handling.

#ifndef LUABIND_FAULT_GUARD_HPP_INCLUDED
#define LUABIND_FAULT_GUARD_HPP_INCLUDED

#include <luabind/config.hpp>

struct lua_State;

namespace luabind
{
#if defined(__APPLE__)
	typedef bool (*fault_guard_enabled_fun)();

	// Installs the SIGSEGV/SIGBUS handler and binds the guard to the calling
	// thread. The guard is armed only while enabled() returns true.
	LUABIND_API void set_fault_guard(fault_guard_enabled_fun enabled);
#endif

	namespace detail
	{
#if defined(__APPLE__)
		LUABIND_API bool fault_guard_armed();
		LUABIND_API int fault_guarded_call(lua_State* L, int (*fn)(lua_State*, void*), void* ctx, bool& faulted);

		// Calls f(L). Sets faulted and returns 0 when the call crashed and was recovered.
		template <class F>
		int guarded_dispatch(lua_State* L, F& f, bool& faulted)
		{
			if (!fault_guard_armed())
				return f(L);

			return fault_guarded_call(L, [](lua_State* L, void* ctx) { return (*static_cast<F*>(ctx))(L); }, &f, faulted);
		}
#else
		template <class F>
		int guarded_dispatch(lua_State* L, F& f, bool&)
		{
			return f(L);
		}
#endif
	}
}

#endif // LUABIND_FAULT_GUARD_HPP_INCLUDED

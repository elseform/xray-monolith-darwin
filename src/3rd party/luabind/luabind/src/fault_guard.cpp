// Busy Hands fault guard for luabind dispatch on Darwin. See fault_guard.hpp.

#include "luabind_api.h"
#include <luabind/detail/fault_guard.hpp>

#if defined(__APPLE__)

#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <string.h>

extern "C" void* luaJIT_xr_cframe(lua_State* L);

namespace luabind
{
	namespace
	{
		struct guard_frame
		{
			sigjmp_buf env;
			lua_State* L;
			void* cframe;
			guard_frame* prev;
		};

		fault_guard_enabled_fun g_enabled = nullptr;
		pthread_t g_thread;
		// Written only by g_thread; the handler reads it only on g_thread.
		guard_frame* volatile g_current = nullptr;
		struct sigaction g_old_segv;
		struct sigaction g_old_bus;

		struct restore_current
		{
			guard_frame* prev;
			~restore_current() { g_current = prev; }
		};

		void fault_handler(int sig, siginfo_t* info, void* uctx)
		{
			if (pthread_equal(pthread_self(), g_thread))
			{
				guard_frame* frame = g_current;
				// Recover only when the fault happened in C++ code called directly
				// by the guarded dispatch. If Lua was entered since (a nested pcall
				// or coroutine), jumping back would skip live Lua frames.
				if (frame && luaJIT_xr_cframe(frame->L) == frame->cframe)
					siglongjmp(frame->env, 1);
			}

			struct sigaction* old = sig == SIGBUS ? &g_old_bus : &g_old_segv;
			if ((old->sa_flags & SA_SIGINFO) && old->sa_sigaction)
			{
				old->sa_sigaction(sig, info, uctx);
				return;
			}
			if (!(old->sa_flags & SA_SIGINFO) && old->sa_handler != SIG_DFL && old->sa_handler != SIG_IGN)
			{
				old->sa_handler(sig);
				return;
			}

			// Default handling: restore it and let the faulting instruction run again.
			sigaction(sig, old, nullptr);
		}
	}

	void set_fault_guard(fault_guard_enabled_fun enabled)
	{
		static bool installed = false;
		g_thread = pthread_self();
		g_enabled = enabled;
		if (installed)
			return;
		installed = true;

		struct sigaction action;
		memset(&action, 0, sizeof(action));
		action.sa_sigaction = fault_handler;
		// SA_NODEFER keeps the signal unblocked after the jump, so the jump
		// needs no signal mask restore (sigsetjmp(env, 0) stays cheap).
		action.sa_flags = SA_SIGINFO | SA_NODEFER;
		sigemptyset(&action.sa_mask);
		sigaction(SIGSEGV, &action, &g_old_segv);
		sigaction(SIGBUS, &action, &g_old_bus);
	}

	namespace detail
	{
		bool fault_guard_armed()
		{
			return g_enabled && pthread_equal(pthread_self(), g_thread) && g_enabled();
		}

		int fault_guarded_call(lua_State* L, int (*fn)(lua_State*, void*), void* ctx, bool& faulted)
		{
			guard_frame frame;
			frame.L = L;
			frame.cframe = luaJIT_xr_cframe(L);
			frame.prev = g_current;
			// Lua errors unwind through here as C++ exceptions on Darwin
			// (LUAJIT_UNWIND_EXTERNAL), so the destructor also runs for them.
			restore_current restore{frame.prev};

			if (sigsetjmp(frame.env, 0) != 0)
			{
				faulted = true;
				return 0;
			}

			g_current = &frame;
			return fn(L, ctx);
		}
	}
}

#endif

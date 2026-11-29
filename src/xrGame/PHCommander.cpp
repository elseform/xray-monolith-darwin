#include "stdafx.h"
#include "PHCommander.h"

#include "phsimplecalls.h"
#ifdef __APPLE__
#include "PHCallTrace.h"
#include <execinfo.h>

extern void printLuaStack();

void ph_call_trace::report_removal(const Frame& frame)
{
    Msg("! [PHCallTrace] remove_active_call call=%p condition=%p action=%p phase=%s",
        frame.call, frame.condition, frame.action, frame.phase);
    if (current_lua)
    {
        lua_Debug info;
        for (int i = 0; lua_getstack(current_lua, i, &info); ++i)
            if (lua_getinfo(current_lua, "nSl", &info))
                Msg("! [PHCallTrace] lua %d %s:%d %s", i, info.short_src,
                    info.currentline, info.name ? info.name : "");
    }
    else
        printLuaStack();
    void* stack[32];
    const int count = backtrace(stack, 32);
    char** symbols = backtrace_symbols(stack, count);
    if (symbols)
    {
        for (int i = 0; i < count; ++i)
            Msg("! [PHCallTrace] native %s", symbols[i]);
        std::free(symbols);
    }
    xrLogger::FlushLogForExit();
}
#endif
#ifdef DEBUG
//#include "phworld.h"
//extern CPHWorld	*ph_world;
#include "../xrphysics/IPHWorld.h"
#endif

CPHCall::CPHCall(CPHCondition* condition, CPHAction* action)
{
	m_action = action;
	m_condition = condition;
	b_removed = false;
}

CPHCall::~CPHCall()
{
#ifdef __APPLE__
    ph_call_trace::removing(this);
#endif
	xr_delete(m_action);
	xr_delete(m_condition);
}

bool CPHCall::obsolete()
{
	if (is_removed()) return true;
#ifdef __APPLE__
    ph_call_trace::Scope trace(this, m_condition, m_action, "action_obsolete");
    if (!m_action || m_action->obsolete()) return true;
    trace.phase("condition_obsolete");
    return !m_condition || m_condition->obsolete();
#else
	return !m_action || m_action->obsolete() || !m_condition || m_condition->obsolete();
#endif
}

void CPHCall::check()
{
#ifdef __APPLE__
    ph_call_trace::Scope trace(this, m_condition, m_action, "condition");
#endif
	if(!m_condition) return;
	if(!m_condition->is_true()) return;
	if(is_removed()) return;
	if(!m_action) return;
#ifdef __APPLE__
    trace.phase("action");
#endif
	m_action->run();
}

bool CPHCall::equal(CPHReqComparerV* cmp_condition, CPHReqComparerV* cmp_action)
{
	return m_action->compare(cmp_action) && m_condition->compare(cmp_condition);
}

bool CPHCall::is_any(CPHReqComparerV* v)
{
	return m_action->compare(v) || m_condition->compare(v);
}

void delete_call(CPHCall* & call)
{
	try
	{
		xr_delete(call);
	}
	catch (...)
	{
		call = NULL;
	}
}

/////////////////////////////////////////////////////////////////////////////////
CPHCommander::~CPHCommander()
{
	clear();
}

void CPHCommander::clear()
{
	xrCriticalSectionGuard guard(&lock);
	if (m_update_depth > 0)
	{
		for (CPHCall* call : m_calls)
		{
			if (call)
				call->mark_removed();
		}
		while (m_calls_as_add_buffer.size())
		{
			remove_call(m_calls_as_add_buffer.end() - 1, m_calls_as_add_buffer);
		}
		while (m_calls_as_remove_buffer.size())
		{
			remove_call(m_calls_as_remove_buffer.end() - 1, m_calls_as_remove_buffer);
		}
		return;
	}
	while (m_calls.size())
	{
		remove_call(m_calls.end() - 1);
	}
	while (m_calls_as_add_buffer.size())
	{
		remove_call(m_calls_as_add_buffer.end() - 1);
	}
	while (m_calls_as_remove_buffer.size())
	{
		remove_call(m_calls_as_remove_buffer.end() - 1);
	}
}

void CPHCommander::update()
{
	xrCriticalSectionGuard guard(&lock);
	PROF_EVENT("CPHCommander::update", PROF_CAT(Physics));
	struct UpdateScope
	{
		CPHCommander& commander;
		explicit UpdateScope(CPHCommander& c) : commander(c) { ++commander.m_update_depth; }
		~UpdateScope()
		{
			if (--commander.m_update_depth == 0)
			{
				auto& cs = commander.m_calls;
				cs.erase(
					std::remove_if(cs.begin(), cs.end(), [](CPHCall* call) {
						if (!call || call->is_removed())
						{
							delete_call(call);
							return true;
						}
						return false;
					}),
					cs.end());
			}
		}
	} scope(*this);
	for (u32 i = 0; i < m_calls.size(); i++)
	{
		CPHCall* call = m_calls[i];
		if (!call || call->is_removed())
			continue;

		try
		{
			call->check();
		}
		catch (...)
		{
			Msg("! [PHCommander level.add_call] fatal error in callback, removing");
			call->mark_removed();
			continue;
		}

		if (call->is_removed() || call->obsolete())
		{
			call->mark_removed();
			continue;
		}
	}
}




void CPHCommander::add_call(CPHCondition* condition, CPHAction* action, PHCALL_STORAGE& cs)
{
	xrCriticalSectionGuard guard(&lock);
	cs.push_back(xr_new<CPHCall>(condition, action));
}

void CPHCommander::add_call(CPHCondition* condition, CPHAction* action)
{
	add_call(condition, action, m_calls);
}

void CPHCommander::remove_call(PHCALL_I i, PHCALL_STORAGE& cs)
{
	xrCriticalSectionGuard guard(&lock);
#ifdef DEBUG
	const CPHCallOnStepCondition	* esc  = smart_cast<const CPHCallOnStepCondition*>((*i)->condition());
	const CPHConstForceAction		* cfa = smart_cast<const CPHConstForceAction*>((*i)->action());
	if(esc&&cfa)
	{
		Fvector f = cfa->force();
		float m = f.magnitude();
		if(m>EPS_S)
				f.mul(1.f/m);
		//Msg(" const force removed: force: %f,  remove step: %d  world step: %d ,dir(%f,%f,%f) ", m, esc->step(), (u32)physics_world()->StepsNum(), f.x, f.y , f.z ); 
	}
#endif
	if (&cs == &m_calls && m_update_depth > 0)
	{
		if (*i)
			(*i)->mark_removed();
		return;
	}
	delete_call(*i);
	cs.erase(i);
}

void CPHCommander::remove_call(PHCALL_I i)
{
	remove_call(i, m_calls);
}


struct SFEqualPred
{
	CPHReqComparerV *cmp_condition, *cmp_action;

	SFEqualPred(CPHReqComparerV* cmp_c, CPHReqComparerV* cmp_a)
	{
		cmp_condition = cmp_c;
		cmp_action = cmp_a;
	}

	bool operator()(CPHCall* call)
	{
		return call && !call->is_removed() && call->equal(cmp_condition, cmp_action);
	}
};

struct SFRemovePred2
{
	CPHReqComparerV *cmp_condition, *cmp_action;

	SFRemovePred2(CPHReqComparerV* cmp_c, CPHReqComparerV* cmp_a)
	{
		cmp_condition = cmp_c;
		cmp_action = cmp_a;
	}

	bool operator()(CPHCall* call)
	{
		if (call->equal(cmp_condition, cmp_action))
		{
			delete_call(call);
			return true;
		}
		return false;
	}
};

PHCALL_I CPHCommander::find_call(CPHReqComparerV* cmp_condition, CPHReqComparerV* cmp_action, PHCALL_STORAGE& cs)
{
	xrCriticalSectionGuard guard(&lock);
	return std::find_if(cs.begin(), cs.end(), SFEqualPred(cmp_condition, cmp_action));
}

PHCALL_I CPHCommander::find_call(CPHReqComparerV* cmp_condition, CPHReqComparerV* cmp_action)
{
	return find_call(cmp_condition, cmp_action, m_calls);
}

bool CPHCommander::has_call(CPHReqComparerV* cmp_condition, CPHReqComparerV* cmp_action)
{
	return find_call(cmp_condition, cmp_action) != m_calls.end();
}

void CPHCommander::remove_call(CPHReqComparerV* cmp_condition, CPHReqComparerV* cmp_action, PHCALL_STORAGE& cs)
{
	xrCriticalSectionGuard guard(&lock);
	if (&cs == &m_calls && m_update_depth > 0)
	{
		for (u32 i = 0; i < cs.size(); ++i)
		{
			if (cs[i] && !cs[i]->is_removed() && cs[i]->equal(cmp_condition, cmp_action))
				cs[i]->mark_removed();
		}
		return;
	}
	cs.erase(
		std::remove_if(
			cs.begin(),
			cs.end(),
			SFRemovePred2(
				cmp_condition,
				cmp_action
			)
		),
		cs.end()
	);
}

void CPHCommander::remove_call(CPHReqComparerV* cmp_condition, CPHReqComparerV* cmp_action)
{
	remove_call(cmp_condition, cmp_action, m_calls);
}

bool CPHCommander::add_call_unique(CPHCondition* condition, CPHReqComparerV* cmp_condition, CPHAction* action,
                                   CPHReqComparerV* cmp_action, PHCALL_STORAGE& cs)
{
	if (cs.end() == find_call(cmp_condition, cmp_action, cs))
	{
		add_call(condition, action, cs);
		return true;
	}
	return false;
}

bool CPHCommander::add_call_unique(CPHCondition* condition, CPHReqComparerV* cmp_condition, CPHAction* action,
                                   CPHReqComparerV* cmp_action)
{
	return add_call_unique(condition, cmp_condition, action, cmp_action, m_calls);
}

struct SRemoveRped
{
	CPHReqComparerV* cmp_object;

	SRemoveRped(CPHReqComparerV* cmp_o)
	{
		cmp_object = cmp_o;
	}

	bool operator()(CPHCall* call)
	{
		if (call->is_any(cmp_object))
		{
			delete_call(call);
			return true;
		}
		else
			return false;
	}
};

void CPHCommander::remove_calls(CPHReqComparerV* cmp_object, PHCALL_STORAGE& cs)
{
	xrCriticalSectionGuard guard(&lock);
	if (&cs == &m_calls && m_update_depth > 0)
	{
		for (u32 i = 0; i < cs.size(); ++i)
		{
			if (cs[i] && !cs[i]->is_removed() && cs[i]->is_any(cmp_object))
				cs[i]->mark_removed();
		}
		return;
	}
	cs.erase(
		std::remove_if(
			cs.begin(),
			cs.end(),
			SRemoveRped(cmp_object)
		),
		cs.end()
	);
}


void CPHCommander::remove_calls(CPHReqComparerV* cmp_object)
{
	remove_calls(cmp_object, m_calls);
}

void CPHCommander::add_call_unique_as(CPHCondition* condition, CPHReqComparerV* cmp_condition, CPHAction* action,
                                      CPHReqComparerV* cmp_action)
{
	add_call_unique(condition, cmp_condition, action, cmp_action, m_calls_as_add_buffer);
}

void CPHCommander::add_call_as(CPHCondition* condition, CPHAction* action)
{
	add_call(condition, action, m_calls_as_add_buffer);
}


PHCALL_I CPHCommander::find_call_as(CPHReqComparerV* cmp_condition, CPHReqComparerV* cmp_action)
{
	return find_call(cmp_condition, cmp_action, m_calls);
}

void CPHCommander::remove_call_as(CPHReqComparerV* cmp_condition, CPHReqComparerV* cmp_action)
{
	remove_call(cmp_condition, cmp_action, m_calls_as_add_buffer);
}

void CPHCommander::remove_calls_as(CPHReqComparerV* cmp_object)
{
}

void CPHCommander::update_as()
{
}


void CPHCommander::phys_shell_relcase(CPhysicsShell* sh)
{
	CPHReqComparerHasShell c(sh);
	remove_calls(&c);
}

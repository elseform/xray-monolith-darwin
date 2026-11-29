#include "stdafx.h"
#include "PHOwnerTrace.h"

#ifdef __APPLE__
#include "ExtendedGeom.h"
#include "PhysicsOwnerTracker.h"
#include "../xrCore/DarwinEnv.h"
#include <mutex>

namespace physics_owner_trace
{
bool enabled()
{
    static const bool value = darwin_env::debug();
    return value;
}

struct State
{
    std::mutex mutex;
    Tracker tracker;
    State() { Msg("* [ph-owner] lifetime tracking enabled"); }
};

static State& state()
{
    // Survives late engine-object teardown at process exit.
    static State* value = new State;
    return *value;
}

template<class Operation>
static void check(Operation operation)
{
    if (!enabled()) return;
    Failure failure;
    {
        auto& s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        failure = operation(s.tracker);
    }
    // Fatal reporting may reenter engine teardown. Never hold the tracker lock here.
    if (failure)
    {
        Msg("! [ph-owner] %s; geom=%p owner=%p %s", failure.reason,
            failure.geom, failure.owner, failure.identity.c_str());
        if (failure.expectedVptr || failure.observedVptr)
            Msg("! [ph-owner] expected_vptr=%p observed_vptr=%p",
                reinterpret_cast<void*>(failure.expectedVptr), reinterpret_cast<void*>(failure.observedVptr));
        xrLogger::FlushLogForExit();
        Debug.fatal(DEBUG_INFO, "Physics owner lifetime violation: %s", failure.reason);
    }
}

void ownerCreated(const IPhysicsShellHolder* owner)
{
    check([&](Tracker& t) { return t.createOwner(owner); });
}

void ownerDescribed(const IPhysicsShellHolder* owner, unsigned id, const char* name, const char* section)
{
    check([&](Tracker& t) {
        std::uintptr_t vptr;
        std::memcpy(&vptr, owner, sizeof(vptr));
        t.describeOwner(owner, vptr, "id=" + std::to_string(id) + " name=" +
            (name ? name : "") + " section=" + (section ? section : ""));
        return Failure{};
    });
}

void ownerDestroyed(const IPhysicsShellHolder* owner)
{
    check([&](Tracker& t) { return t.destroyOwner(owner); });
}

void geomCreated(const dxGeom* geom, const dxGeomUserData* data)
{
    check([&](Tracker& t) { return t.createGeom(geom, data); });
}

void geomDestroyed(const dxGeom* geom, const dxGeomUserData* data)
{
    check([&](Tracker& t) {
        auto failure = t.checkStorage(geom, data);
        if (!failure) t.destroyGeom(geom);
        return failure;
    });
}

void geomOwnerSet(const dxGeom* geom, const dxGeomUserData* data, const IPhysicsShellHolder* owner)
{
    check([&](Tracker& t) {
        auto failure = t.checkStorage(geom, data);
        return failure ? failure : t.setOwner(geom, owner);
    });
}

void validate(const dxGeom* geom, const dxGeomUserData* data)
{
    check([&](Tracker& t) {
        auto failure = t.checkStorage(geom, data);
        if (failure || !data) return failure;
        const auto* owner = data->ph_ref_object;
        failure = t.checkOwner(geom, owner);
        if (failure || !owner) return failure;
        std::uintptr_t vptr;
        std::memcpy(&vptr, owner, sizeof(vptr));
        return t.checkVptr(geom, owner, vptr);
    });
}
}
#endif

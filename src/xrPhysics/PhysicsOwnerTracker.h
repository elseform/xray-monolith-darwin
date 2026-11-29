#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>

// Diagnostic bookkeeping only. Never takes ownership of engine objects.
namespace physics_owner_trace
{
struct Failure
{
    const char* reason = nullptr;
    const void* geom = nullptr;
    const void* owner = nullptr;
    std::string identity;
    std::uintptr_t expectedVptr = 0;
    std::uintptr_t observedVptr = 0;
    explicit operator bool() const { return reason != nullptr; }
};

class Tracker
{
    struct Owner
    {
        std::uint64_t generation;
        std::uintptr_t vptr = 0;
        std::string identity;
    };
    struct Geom
    {
        const void* data;
        const void* owner = nullptr;
        std::uint64_t generation = 0;
    };
    std::unordered_map<const void*, Owner> owners;
    std::unordered_map<const void*, Geom> geoms;
    std::uint64_t generation = 0;

public:
    Failure createOwner(const void* owner)
    {
        if (!owners.emplace(owner, Owner{++generation, 0, {}}).second)
            return {"owner address registered twice", nullptr, owner, {}};
        return {};
    }

    void describeOwner(const void* owner, std::uintptr_t vptr, std::string identity)
    {
        auto it = owners.find(owner);
        if (it != owners.end())
        {
            it->second.vptr = vptr;
            it->second.identity = std::move(identity);
        }
    }

    Failure destroyOwner(const void* owner)
    {
        auto it = owners.find(owner);
        if (it == owners.end())
            return {"unregistered owner destroyed", nullptr, owner, {}};
        for (const auto& entry : geoms)
            if (entry.second.owner == owner)
                return {"owner destroyed with live geometry", entry.first, owner, it->second.identity};
        owners.erase(it);
        return {};
    }

    Failure createGeom(const void* geom, const void* data)
    {
        if (!geoms.emplace(geom, Geom{data}).second)
            return {"geometry address registered twice", geom, nullptr, {}};
        return {};
    }

    Failure checkStorage(const void* geom, const void* data) const
    {
        auto it = geoms.find(geom);
        if (it == geoms.end())
            return data ? Failure{"unregistered geometry userdata", geom, nullptr, {}} : Failure{};
        if (it->second.data != data)
            return {"geometry userdata pointer changed", geom, it->second.owner, {}};
        return {};
    }

    void destroyGeom(const void* geom) { geoms.erase(geom); }

    Failure setOwner(const void* geom, const void* owner)
    {
        auto it = geoms.find(geom);
        if (it == geoms.end())
            return {"owner assigned to unregistered geometry", geom, owner, {}};
        auto object = owners.find(owner);
        if (owner && object == owners.end())
            return {"geometry assigned an unregistered owner", geom, owner, {}};
        it->second.owner = owner;
        it->second.generation = owner ? object->second.generation : 0;
        return {};
    }

    Failure checkOwner(const void* geom, const void* owner) const
    {
        auto it = geoms.find(geom);
        if (it == geoms.end())
            return {"owner read from unregistered geometry", geom, owner, {}};
        if (it->second.owner != owner)
        {
            auto expected = owners.find(it->second.owner);
            return {"geometry owner pointer changed without setter", geom, owner,
                expected == owners.end() ? std::string{} : expected->second.identity};
        }
        if (!owner) return {};
        auto object = owners.find(owner);
        if (object == owners.end() || object->second.generation != it->second.generation)
            return {"geometry references an expired owner", geom, owner, {}};
        return {};
    }

    Failure checkVptr(const void* geom, const void* owner, std::uintptr_t vptr) const
    {
        auto it = owners.find(owner);
        if (it != owners.end() && it->second.vptr && it->second.vptr != vptr)
            return {"live owner vtable pointer changed", geom, owner, it->second.identity,
                it->second.vptr, vptr};
        return {};
    }
};
}

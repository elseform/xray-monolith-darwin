#pragma once

#ifdef __APPLE__
struct dxGeom;
struct dxGeomUserData;
class IPhysicsShellHolder;

namespace physics_owner_trace
{
bool enabled();
void ownerCreated(const IPhysicsShellHolder* owner);
void ownerDescribed(const IPhysicsShellHolder* owner, unsigned id, const char* name, const char* section);
void ownerDestroyed(const IPhysicsShellHolder* owner);
void geomCreated(const dxGeom* geom, const dxGeomUserData* data);
void geomDestroyed(const dxGeom* geom, const dxGeomUserData* data);
void geomOwnerSet(const dxGeom* geom, const dxGeomUserData* data, const IPhysicsShellHolder* owner);
void validate(const dxGeom* geom, const dxGeomUserData* data);
}
#endif

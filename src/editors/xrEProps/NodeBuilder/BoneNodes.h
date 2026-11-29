#pragma once
#ifndef ENGINE_API
#define ENGINE_API
#endif
#ifndef ECORE_API
#define ECORE_API
#endif
#include "xrEngine/bone.h"
#include "Nodes.h"

class CNodeBone:
	public INodeUnknown
{
	CBone* BonePtr = nullptr;

	xr_string BoneName;
	float Mass = 0;

	Fvector3 MassPos = {};
	Fvector3 Pos = {};
	Fvector3 Rot = {};

public:
	CNodeBone(const char* Name);
	void Draw() override;

	void SetBone(CBone* Ptr);
};

class CNodeShape :
	public INodeUnknown
{
	bool Pickable = true;
	bool Physics = true;
	bool RemoveAfterBreak = false;
	bool FogCollider = true;
	int Type = SBoneShape::stNone;

	SBoneShape* ShapePtr = nullptr;

public:
	CNodeShape();
	void Draw() override;

	void SetShape(SBoneShape* Ptr);

public:
	inline bool operator==(const SBoneShape& Left)
	{
		if (!ShapePtr) return false;
		if (Left.type != ShapePtr->type || Left.flags != ShapePtr->flags)
			return false;
		switch (ShapePtr->type)
		{
		case SBoneShape::stBox:
			return Left.box.m_halfsize.similar(ShapePtr->box.m_halfsize) &&
			       Left.box.m_translate.similar(ShapePtr->box.m_translate);
		case SBoneShape::stSphere:
			return Left.sphere.P.similar(ShapePtr->sphere.P) && fsimilar(Left.sphere.R, ShapePtr->sphere.R);
		case SBoneShape::stCylinder:
			return Left.cylinder.m_center.similar(ShapePtr->cylinder.m_center) &&
			       Left.cylinder.m_direction.similar(ShapePtr->cylinder.m_direction) &&
			       fsimilar(Left.cylinder.m_height, ShapePtr->cylinder.m_height) &&
			       fsimilar(Left.cylinder.m_radius, ShapePtr->cylinder.m_radius);
		default:
			return true;
		}
	}
};
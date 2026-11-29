#include "stdafx.h"

#include "../xrEngine/bone.h"
#include "../xrEngine/envelope.h"
#include "../xrEngine/GameMtlLib.h"
#include "UI_ToolsCustom.h"

void CBone::ShapeScale(const Fvector& _amount)
{
    switch (shape.type) {
    case SBoneShape::stBox: {
        Fvector amount = _amount;
        //		Fmatrix _IT;_IT.invert(_LTransform());
        //		_IT.transform_dir(amount,_amount);
        //		if (Tools->GetSettings(etfCSParent)) _IT.transform_dir(amount);
        shape.box.m_halfsize.add(amount);
        if (shape.box.m_halfsize.x < EPS) shape.box.m_halfsize.x = EPS;
        if (shape.box.m_halfsize.y < EPS) shape.box.m_halfsize.y = EPS;
        if (shape.box.m_halfsize.z < EPS) shape.box.m_halfsize.z = EPS;
    }break;
    case SBoneShape::stSphere:
        shape.sphere.R += _amount.x;			if (shape.sphere.R < EPS) shape.sphere.R = EPS;
        break;
    case SBoneShape::stCylinder:
        shape.cylinder.m_height += _amount.z; 	if (shape.cylinder.m_height < EPS) shape.cylinder.m_height = EPS;
        shape.cylinder.m_radius += _amount.x; 	if (shape.cylinder.m_radius < EPS) shape.cylinder.m_radius = EPS;
        break;
    }
}

void CBone::ShapeRotate(const Fvector& _amount)
{
    Fvector amount = _amount;
    Fmatrix _IT; _IT.invert(_LTransform());
    if (Tools->GetSettings(etfCSParent)) _IT.transform_dir(amount);
    switch (shape.type) {
    case SBoneShape::stBox: {
        Fmatrix R;
        R.setXYZi(amount.x, amount.y, amount.z);
        shape.box.transform(shape.box, R);
    }break;
    case SBoneShape::stSphere:	break;
    case SBoneShape::stCylinder: {
        Fmatrix R;
        R.setXYZi(amount.x, amount.y, amount.z);
        R.transform_dir(shape.cylinder.m_direction);
    }break;
    }
}

void CBone::ShapeMove(const Fvector& _amount)
{
    Fvector amount = _amount;
    Fmatrix _IT; _IT.invert(_LTransform());
    if (Tools->GetSettings(etfCSParent)) _IT.transform_dir(amount);
    switch (shape.type) {
    case SBoneShape::stBox:
        shape.box.m_translate.add(amount);
        break;
    case SBoneShape::stSphere:
        shape.sphere.P.add(amount);
        break;
    case SBoneShape::stCylinder: {
        shape.cylinder.m_center.add(amount);
    }break;
    }
}

void CBone::BindRotate(const Fvector& _amount)
{
    rest_rotate.add(_amount);
}

void CBone::BindMove(const Fvector& _amount)
{
    rest_offset.add(_amount);
}

bool CBone::Pick(float& dist, const Fvector& S, const Fvector& D, const Fmatrix& parent)
{
    Fvector start, dir;
    Fmatrix M; M.mul_43(parent, _LTransform());
    M.invert();
    M.transform_tiny(start, S);
    M.transform_dir(dir, D);
    switch (shape.type) {
    case SBoneShape::stBox:		return shape.box.intersect(start, dir, dist);
    case SBoneShape::stSphere:  return shape.sphere.intersect(start, dir, dist);
    case SBoneShape::stCylinder:return shape.cylinder.intersect(start, dir, dist);
    default:
        Fsphere S;
        S.P.set(0, 0, 0);
        S.R = 0.025f;
        return S.intersect(start, dir, dist);
    }
}

void CBone::BoneRotate(const Fvector& _axis, float angle)
{
    if (!fis_zero(angle)) {
        if (Tools->GetSettings(etfCSParent)) {
            // bind pose CS
            mot_rotate.x += _axis.x * angle;
            mot_rotate.y += _axis.y * angle;
            mot_rotate.z += _axis.z * angle;

            ClampByLimits();
            /*
                        Fmatrix mBind,mBindI,mLocal,mRotate,mLocalBP;
                        mBind.setXYZi		(rest_rotate);
                        mBindI.invert		(mBind);
                        mLocal.setXYZi		(mot_rotate);
                        Fvector axis;
                        mBind.transform		(axis,_axis);
                        mRotate.rotation	(axis,angle);
                        mLocal.mulA			(mRotate);

                        mLocalBP.mul		(mBindI,mLocal);
                        Fvector mot;
                        mLocalBP.getXYZi	(mot);

                        IK_data.clamp_by_limits(mot);

                        mLocalBP.setXYZi	(mot);
                        mLocal.mul			(mBind,mLocalBP);
                        mLocal.getXYZi		(mot_rotate);
            */
        }
        else {
            // local CS
            Fmatrix mBind, mBindI, mRotate, mLocal, mLocalBP;
            mBind.setXYZi(rest_rotate);
            mBindI.invert(mBind);

            Fvector axis;
            _MTransform().transform_dir(axis, _axis);

            // rotation
            mRotate.rotation(axis, angle);
            mLocal.mul(mRotate, _MTransform());
            mLocal.getXYZi(mot_rotate);

            // local clamp
            Fvector mot;
            mLocalBP.mul(mBindI, mLocal);
            mLocalBP.getXYZi(mot);

            IK_data.clamp_by_limits(mot);

            mLocalBP.setXYZi(mot);
            mLocal.mul(mBind, mLocalBP);
            mLocal.getXYZi(mot_rotate);
        }
    }
}
void CBone::BoneMove(const Fvector& _amount)
{
    Fvector amount = _amount;
    switch (IK_data.type) {
    case jtSlider:
        amount.x = 0.f;
        amount.y = 0.f;
        rest_i_transform.transform(mot_offset);
        mot_offset.add(amount);
        clamp(mot_offset.z, rest_offset.z + IK_data.limits[0].limit.x, rest_offset.z + IK_data.limits[0].limit.y);
        rest_transform.transform(mot_offset);
        break;
    }
}

void CBone::ClampByLimits()
{
    Fmatrix mBind, mBindI, mLocal, mLocalBP;
    mBind.setXYZi(rest_rotate);
    mBindI.invert(mBind);

    mLocal.setXYZi(mot_rotate);
    mLocalBP.mul(mBindI, mLocal);
    Fvector mot;
    mLocalBP.getXYZi(mot);

    IK_data.clamp_by_limits(mot);

    mLocalBP.setXYZi(mot);
    mLocal.mul(mBind, mLocalBP);
    mLocal.getXYZi(mot_rotate);
}

ECORE_API void ShapeRotate(CBone& Bone, const Fvector& _amount)
{
    Fvector amount = _amount;
    Fmatrix _IT; _IT.invert(Bone._LTransform());
    if (Tools->GetSettings(etfCSParent)) _IT.transform_dir(amount);
    switch (Bone.shape.type) {
    case SBoneShape::stBox: {
        Fmatrix R;
        R.setXYZi(amount.x, amount.y, amount.z);
        Bone.shape.box.transform(Bone.shape.box, R);
    }break;
    case SBoneShape::stSphere:	break;
    case SBoneShape::stCylinder: {
        Fmatrix R;
        R.setXYZi(amount.x, amount.y, amount.z);
        R.transform_dir(Bone.shape.cylinder.m_direction);
    }break;
    }
}

ECORE_API void ShapeMove(CBone& Bone, const Fvector& _amount)
{
    Fvector amount = _amount;
    Fmatrix _IT; _IT.invert(Bone._LTransform());
    if (Tools->GetSettings(etfCSParent)) _IT.transform_dir(amount);
    switch (Bone.shape.type) {
    case SBoneShape::stBox:
        Bone.shape.box.m_translate.add(amount);
        break;
    case SBoneShape::stSphere:
        Bone.shape.sphere.P.add(amount);
        break;
    case SBoneShape::stCylinder: {
        Bone.shape.cylinder.m_center.add(amount);
    }break;
    }
}

ECORE_API void BoneRotate(CBone& Bone, const Fvector& _axis, float angle)
{
    if (!fis_zero(angle)) {
        if (Tools->GetSettings(etfCSParent)) {
            Fvector mot = Bone._Rotate();
            mot.x += _axis.x * angle;
            mot.y += _axis.y * angle;
            mot.z += _axis.z * angle;
            Bone._Update(Bone._Offset(), mot);

            Bone.ClampByLimits();
        }
        else {
            Fmatrix mBind, mBindI, mRotate, mLocal, mLocalBP;
            mBind.setXYZi(Bone._RestRotate());
            mBindI.invert(mBind);

            Fvector axis;
            Bone._MTransform().transform_dir(axis, _axis);

            mRotate.rotation(axis, angle);
            mLocal.mul(mRotate, Bone._MTransform());
            Fvector mot_r;
            mLocal.getXYZi(mot_r);
            Bone._Update(Bone._Offset(), mot_r);

            Fvector mot;
            mLocalBP.mul(mBindI, mLocal);
            mLocalBP.getXYZi(mot);

            Bone.IK_data.clamp_by_limits(mot);

            mLocalBP.setXYZi(mot);
            mLocal.mul(mBind, mLocalBP);
            mLocal.getXYZi(mot_r);
            Bone._Update(Bone._Offset(), mot_r);
        }
    }
}

#if 0
#include "../Include/xrRender/FactoryPtr.h"
#include "../Include/xrRender/UIShader.h"
#endif
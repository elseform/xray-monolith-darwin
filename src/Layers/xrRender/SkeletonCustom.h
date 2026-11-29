//---------------------------------------------------------------------------
#ifndef SkeletonCustomH
#define SkeletonCustomH
#ifdef __APPLE__
#include "temporal_history.h"
#endif

#include		"fhierrarhyvisual.h"
#include		"../../xrEngine/bone.h"
#include		"../../Include/xrRender/Kinematics.h"
#include "../../xrEngine/IRenderable.h"
#include <atomic>
#include <bit>
#include <optional>

// refs
class CKinematics;
class CInifile;
class CBoneData;
class CSkeletonX;
struct SEnumVerticesCallback;

class IRenderable;

#pragma warning(push)
#pragma warning(disable:4275)
class CSkeletonWallmark : public intrusive_base // 4+4+4+12+4+16+16 = 60 + 4 = 64 + 4 = 68
{
#pragma warning(pop)
	CKinematics* m_Parent; // 4
	const Fmatrix* m_XForm; // 4
	ref_shader m_Shader; // 4
	Fvector3 m_ContactPoint; // 12		model space
	float m_fTimeStart; // 4
	float m_fTimeEnd; // 4
public:
#ifdef DEBUG
	u32					used_in_render;	
#endif
	Fsphere m_LocalBounds; // 16		model space
	struct WMFace
	{
		Fvector3 vert [3];
		Fvector2 uv [3];
		u16 bone_id[3][4];
		float weight[3][3];
	};

	DEFINE_VECTOR(WMFace, WMFacesVec, WMFacesVecIt);
	WMFacesVec m_Faces; // 16 
public:
	Fsphere m_Bounds; // 16		world space
public:
	CSkeletonWallmark(CKinematics* p, const Fmatrix* m, ref_shader s, const Fvector& cp, float ts, float te):
		m_Parent(p), m_XForm(m), m_Shader(s), m_fTimeStart(ts), m_ContactPoint(cp), m_fTimeEnd(te)
	{
#ifdef DEBUG
						used_in_render = u32(-1);
#endif
	}

	~CSkeletonWallmark()
#ifdef DEBUG
							;
#else
	{
	}
#endif

	IC CKinematics* Parent() { return m_Parent; }
	IC u32 VCount() { return m_Faces.size() * 3; }
	IC bool Similar(ref_shader& sh, const Fvector& cp, float eps)
	{
		return (m_Shader == sh) && m_ContactPoint.similar(cp, eps);
	}

	IC float TimeStart() { return m_fTimeStart; }
	IC float TimeEnd() { return m_fTimeEnd; }
	IC const Fmatrix* XFORM() { return m_XForm; }
	IC const Fvector3& ContactPoint() { return m_ContactPoint; }
	IC ref_shader Shader() { return m_Shader; }
};

DEFINE_VECTOR(intrusive_ptr<CSkeletonWallmark>, SkeletonWMVec, SkeletonWMVecIt);

// sanity check
#ifdef DEBUG
	struct dbg_marker{
		BOOL*			lock;
		dbg_marker		(BOOL* b)	{lock=b; VERIFY(*lock==FALSE); *lock=TRUE;}
		~dbg_marker		()			{*lock=FALSE;}
	};
#	define _DBG_SINGLE_USE_MARKER	dbg_marker	_dbg_marker(&dbg_single_use_marker)
#else
#	define _DBG_SINGLE_USE_MARKER
#endif

class CKinematics : public FHierrarhyVisual, public IKinematics
{
	typedef FHierrarhyVisual inherited;
	friend class CBoneData;
	friend class CSkeletonX;
public:
#ifdef DEBUG
	BOOL						dbg_single_use_marker;
#endif
	void Bone_Calculate(CBoneData* bd, Fmatrix* parent);
	void CLBone(const CBoneData* bd, CBoneInstance& bi, const Fmatrix* parent, u8 mask_channel = (1 << 0));

	void BoneChain_Calculate(const CBoneData* bd, CBoneInstance& bi, u8 channel_mask, bool ignore_callbacks);
	void Bone_GetAnimPos(Fmatrix& pos, u16 id, u8 channel_mask, bool ignore_callbacks);


	virtual void BuildBoneMatrix(const CBoneData* bd, CBoneInstance& bi, const Fmatrix* parent,
	                             u8 mask_channel = (1 << 0));

	virtual void OnCalculateBones()
	{
	}

public:
	dxRender_Visual* m_lod;

#ifdef OPTIMIZE_CALCULATE_BONES
	IC bool canBeOptimized()
	{
		return spatialParent && spatialParent->canOptimizeCalculateBones;
	}
#endif

protected:
	SkeletonWMVec wallmarks;
	u32 wm_frame;
	u32 CurrentFrame;
#ifdef __APPLE__
    xr_temporal::Transforms<Fmatrix> temporalWorld;
#endif
	Fmatrix	Matrix_Prev;
	Fmatrix Matrix_Temp;

	// Globals
	CInifile* pUserData;
	CBoneInstance* bone_instances; // bone instances
	vecBones* bones; // all bones	(shared)
	u16 bones_size;
	u16 iRoot; // Root bone index

	// Fast search
	accel* bone_map_N; // bones  associations	(shared)	- sorted by name
	accel* bone_map_P; // bones  associations	(shared)	- sorted by name-pointer

	BOOL Update_Visibility;
	u32 UCalc_Time;
	s32 UCalc_Visibox;
	u32 Visibox_frame = 0;
	bool UCalc_ThisFrame;

	Flags64 visimask;
	Flags64 hidden_bones;

	CSkeletonX* LL_GetChild(u32 idx);

	// internal functions
	virtual CBoneData* CreateBoneData(u16 ID) { return xr_new<CBoneData>(ID); }
	virtual void IBoneInstances_Create();
	virtual void IBoneInstances_Destroy();
	void Visibility_Invalidate() { Update_Visibility = TRUE; };
	void Visibility_Update();

	//--DSR-- SilencerOverheat_start
	virtual IRenderVisual* GetVisualByBone(u16 bone_id);
	virtual IRenderVisual* GetVisualByBone(LPCSTR bone_name);
	//--DSR-- SilencerOverheat_end

	void LL_Validate();
public:
	UpdateCallback Update_Callback;
	void* Update_Callback_Param;
public:
	// wallmarks
	void AddWallmark(const Fmatrix* parent, const Fvector3& start, const Fvector3& dir, ref_shader shader, float size, float ttl = 0.f);
	void CalculateWallmarks();
	void RenderWallmark(intrusive_ptr<CSkeletonWallmark> wm, FVF::LIT* & verts, u32 first_face, u32 faces);
	void ClearWallmarks();
public:

	bool PickBone(const Fmatrix& parent_xform, IKinematics::pick_result& r, float dist, const Fvector& start,
	              const Fvector& dir, u16 bone_id);
	virtual void EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id);
public:
	CKinematics();
	virtual ~CKinematics();

	// Low level interface
	u16 _BCL LL_BoneID(LPCSTR B);
	u16 _BCL LL_BoneID(const shared_str& B);
	LPCSTR _BCL LL_BoneName_dbg(u16 ID);

	CInifile* _BCL LL_UserData() { return pUserData; }
	accel* LL_Bones() { return bone_map_N; }
	ICF CBoneInstance& _BCL LL_GetBoneInstance(u16 bone_id)
	{
		VERIFY(bone_id<LL_BoneCount());
		VERIFY(bone_instances);
		return bone_instances[bone_id];
	}

	ICF const CBoneInstance& _BCL LL_GetBoneInstance(u16 bone_id) const
	{
		VERIFY(bone_id<LL_BoneCount());
		VERIFY(bone_instances);
		return bone_instances[bone_id];
	}

	CBoneData& _BCL LL_GetData(u16 bone_id)
	{
		VERIFY(bone_id<LL_BoneCount());
		VERIFY(bones);
		CBoneData& bd = *((*bones)[bone_id]);
		return bd;
	}

	virtual const IBoneData&_BCL GetBoneData(u16 bone_id) const
	{
		VERIFY(bone_id<LL_BoneCount());
		VERIFY(bones);
		CBoneData& bd = *((*bones)[bone_id]);
		return bd;
	}

	CBoneData* _BCL LL_GetBoneData(u16 bone_id)
	{
		VERIFY(bone_id<LL_BoneCount());
		VERIFY(bones);
		u32 sz = sizeof(vecBones);
		u32 sz1 = sizeof(((*bones)[bone_id])->children);
		Msg("sz: %d", sz);
		Msg("sz1: %d", sz1);
		CBoneData* bd = ((*bones)[bone_id]);
		return bd;
	}

	u16 _BCL LL_BoneCount() const { return u16(bones->size()); }

	u16 LL_VisibleBoneCount()
	{
		u32 count = LL_BoneCount();
		u64 mask = (count >= 64) ? ~u64(0) : ((u64(1) << count) - 1);
		return (u16)std::popcount(visimask.flags & mask);
	}

	ICF Fmatrix& _BCL LL_GetTransform(u16 bone_id) { return LL_GetBoneVisible(bone_id) ? LL_GetBoneInstance(bone_id).mTransform : LL_GetBoneInstance(bone_id).mTransformHidden; }
	ICF Fmatrix& _BCL LL_GetTransform_safed(u16 bone_id) { xrCriticalSectionGuard guard(&UCalc_Mutex); return LL_GetBoneVisible(bone_id) ? LL_GetBoneInstance(bone_id).mTransform : LL_GetBoneInstance(bone_id).mTransformHidden; }
	ICF const Fmatrix& _BCL LL_GetTransform(u16 bone_id) const { return LL_GetBoneVisible(bone_id) ? LL_GetBoneInstance(bone_id).mTransform : LL_GetBoneInstance(bone_id).mTransformHidden; }
	ICF void _BCL LL_GetBoneLocalPosition(u16 bone_id, Fvector& result)
	{
		xrCriticalSectionGuard guard(&UCalc_Mutex);
		result = LL_GetBoneInstance(bone_id).mTransform.c;
	}
	ICF void _BCL LL_GetBoneLocalTransform(u16 bone_id, Fmatrix& result)
	{
		xrCriticalSectionGuard guard(&UCalc_Mutex);
		result = LL_GetBoneInstance(bone_id).mTransform;
	}
	ICF void _BCL LL_GetBoneWorldPosition(u16 bone_id, const Fmatrix& xform, Fvector& result)
	{
		LL_GetBoneLocalPosition(bone_id, result);
		xform.transform_tiny(result);
	}
	ICF void _BCL LL_GetBoneWorldTransform(u16 bone_id, const Fmatrix& xform, Fmatrix& result)
	{
		LL_GetBoneLocalTransform(bone_id, result);
		result.mulA_43(xform);
	}
	ICF void _BCL CalculateBBox(BOOL bforce = TRUE)
	{
		static_assert(std::atomic_ref<u32>::required_alignment <= alignof(u32));
		std::atomic_ref<u32> ref_visibox_frame(Visibox_frame);
		if (!bforce && Device.dwFrame == ref_visibox_frame.load(std::memory_order_relaxed))
			return;

		ref_visibox_frame.store(Device.dwFrame, std::memory_order_relaxed);

		Fbox Box;
		Box.invalidate();
		bool has_geometry = false;
		u32 count = u32(bones->size());
		u64 valid_mask = (count >= 64) ? ~u64(0) : ((u64(1) << count) - 1);
		for (u64 m = visimask.flags & valid_mask; m != 0; m &= m - 1)
		{
			u16 b = (u16)std::countr_zero(m);

			Fobb& obb = (*bones)[b]->obb;
			if (fis_zero(obb.m_halfsize.square_magnitude())) continue;
			has_geometry = true;
			Fmatrix& Mbone = LL_GetBoneInstance(b).mTransform;
			Fmatrix Mbox;
			obb.xform_get(Mbox);
			Fmatrix X;
			X.mul_43(Mbone, Mbox);
			Fvector& S = obb.m_halfsize;

			Fvector P, A;
			A.set(-S.x, -S.y, -S.z); X.transform_tiny(P, A); Box.modify(P);
			A.set(-S.x, -S.y, S.z); X.transform_tiny(P, A); Box.modify(P);
			A.set(S.x, -S.y, S.z); X.transform_tiny(P, A); Box.modify(P);
			A.set(S.x, -S.y, -S.z); X.transform_tiny(P, A); Box.modify(P);
			A.set(-S.x, S.y, -S.z); X.transform_tiny(P, A); Box.modify(P);
			A.set(-S.x, S.y, S.z); X.transform_tiny(P, A); Box.modify(P);
			A.set(S.x, S.y, S.z); X.transform_tiny(P, A); Box.modify(P);
			A.set(S.x, S.y, -S.z); X.transform_tiny(P, A); Box.modify(P);
		}

		if (has_geometry)
		{
			static_assert(std::atomic_ref<float>::required_alignment <= alignof(float));
			std::atomic_ref<float>(vis.box.min.x).store(Box.min.x, std::memory_order_relaxed);
			std::atomic_ref<float>(vis.box.min.y).store(Box.min.y, std::memory_order_relaxed);
			std::atomic_ref<float>(vis.box.min.z).store(Box.min.z, std::memory_order_relaxed);
			std::atomic_ref<float>(vis.box.max.x).store(Box.max.x, std::memory_order_relaxed);
			std::atomic_ref<float>(vis.box.max.y).store(Box.max.y, std::memory_order_relaxed);
			std::atomic_ref<float>(vis.box.max.z).store(Box.max.z, std::memory_order_relaxed);
			vis.box.getsphere(vis.sphere.P, vis.sphere.R);
		}
	}
	ICF Fmatrix& LL_GetTransform_R(u16 bone_id) { return LL_GetBoneInstance(bone_id).mRenderTransform; }
	// rendering only
	Fobb& LL_GetBox(u16 bone_id)
	{
		VERIFY(bone_id<LL_BoneCount());
		return (*bones)[bone_id]->obb;
	}

	const Fbox& _BCL GetBox() const { return vis.box; }
	void LL_GetBindTransform(xr_vector<Fmatrix>& matrices);
	int LL_GetBoneGroups(xr_vector<xr_vector<u16>>& groups);

	u16 _BCL LL_GetBoneRoot() { return iRoot; }

	void LL_SetBoneRoot(u16 bone_id)
	{
		VERIFY(bone_id<LL_BoneCount());
		iRoot = bone_id;
	}

	BOOL _BCL LL_GetBoneVisible(u16 bone_id)
	{
		VERIFY(bone_id<LL_BoneCount());
		return visimask.is(u64(1) << (bone_id & 63) /* x86-64 masks the count; BI_NONE is passed for a missing bone */);
	}

	const BOOL _BCL LL_GetBoneVisible(u16 bone_id) const
	{
		VERIFY(bone_id < LL_BoneCount());
		return visimask.is(u64(1) << (bone_id & 63) /* x86-64 masks the count; BI_NONE is passed for a missing bone */);
	}

	void LL_SetBoneVisible(u16 bone_id, BOOL val, BOOL bRecursive);
	u64 _BCL LL_GetBonesVisible() { return visimask.get(); }
	void LL_SetBonesVisible(u64 mask);

	// Main functionality
	virtual void CalculateBones(BOOL bForceExact = FALSE); // Recalculate skeleton
	void CalculateBones_Invalidate();
	bool CopyBonesFrom(IKinematics* from);

	void Callback(UpdateCallback C, void* Param)
	{
		Update_Callback = C;
		Update_Callback_Param = Param;
	}

	//	Callback: data manipulation
	virtual void SetUpdateCallback(UpdateCallback pCallback) { Update_Callback = pCallback; }
	virtual void SetUpdateCallbackParam(void* pCallbackParam) { Update_Callback_Param = pCallbackParam; }

	virtual UpdateCallback GetUpdateCallback() { return Update_Callback; }
	virtual void* GetUpdateCallbackParam() { return Update_Callback_Param; }

	virtual bool NeedUCalc() { return UCalc_ThisFrame; }

	// debug
#ifdef DEBUG
	void							DebugRender			(Fmatrix& XFORM);
#endif
protected:
	virtual shared_str getDebugName() { return dbg_name; }
public:

	// General "Visual" stuff
	virtual void Copy(dxRender_Visual* pFrom);
	virtual void Load(const char* N, IReader* data, u32 dwFlags);
	virtual void Spawn();
	virtual void Depart();
	virtual void Release();

	virtual IKinematicsAnimated* dcast_PKinematicsAnimated() { return 0; }
	virtual IRenderVisual* _BCL dcast_RenderVisual() { return this; }
	virtual IKinematics* _BCL dcast_PKinematics() { return this; }
	//	virtual	CKinematics*		dcast_PKinematics	()				{ return this;	}

	virtual u32 mem_usage(bool bInstance)
	{
		u32 sz = sizeof(*this);
		sz += bone_instances ? bone_instances->mem_usage() : 0;
		if (!bInstance)
		{
			//			sz					+= pUserData?pUserData->mem_usage():0;
			for (vecBonesIt b_it = bones->begin(); b_it != bones->end(); ++b_it)
				sz += sizeof(vecBones::value_type) + (*b_it)->mem_usage();
		}
		return sz;
	}

private:
	bool m_is_original_lod;
};

IC CKinematics* PCKinematics(dxRender_Visual* V) { return V ? (CKinematics*)V->dcast_PKinematics() : 0; }
//---------------------------------------------------------------------------
#endif

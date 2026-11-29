#include "stdafx.h"
#include "EditObject.h"
#include "../xrEngine/bone.h"
#include "../xrEngine/motion.h"

class fBoneNameEQ {
	shared_str	name;
public:
	fBoneNameEQ(shared_str N) : name(N) {};
	IC bool operator() (CBone* B) { return (xr_strcmp(B->Name(),name)==0); }
};
class fBoneWMNameEQ {
	shared_str	wm_name;
public:
	fBoneWMNameEQ(shared_str N) : wm_name(N) {};
	IC bool operator() (CBone* B) { return (xr_strcmp(B->WMap(),wm_name)==0); }
};

ICF bool pred_sort_B(CBone* A, CBone* B)
{
	return (xr_strcmp(A->Name().c_str(),B->Name().c_str())<0);
}

ICF void fill_bones_by_parent(BoneVec& bones,CBone* start)
{
    bones.push_back		(start);
    for (BoneIt b_it=start->children.begin(); b_it!=start->children.end(); b_it++)
    	fill_bones_by_parent(bones,*b_it);
}

static void CalculateAnimBone(CBone* bone, CSMotion* motion, Fmatrix& parent)
{
        Flags8 flags; flags.zero();
    if (motion)
     flags 	= motion->GetMotionFlags(bone->SelfID);

    Fmatrix& M 		= bone->_MTransform();
    Fmatrix& L 		= bone->_LTransform();
    
    const Fvector& r = bone->_Rotate();
    if( ! bone->callback_overwrite()  )
    {
        if ( flags.is(st_BoneMotion::flWorldOrient)){
            M.setXYZi	(r.x,r.y,r.z);
            M.c.set		(bone->_Offset());
            L.mul		(parent,M);
            L.i.set		(M.i);
            L.j.set		(M.j);
            L.k.set		(M.k);

            Fmatrix		 LI; LI.invert(parent);
            M.mulA_43	(LI);
        }else{
            M.setXYZi	(r.x,r.y,r.z);
            M.c.set		(bone->_Offset());
            L.mul		(parent,M);
        }
     }
    if( bone->callback() )
    {
    	bone->callback()( bone );
        M.mul_43( Fmatrix().invert(parent), L );
    }

	bone->_RenderTransform().mul_43(bone->_LTransform(),bone->_RITransform());
}

static void CalculateAnim(CBone* bone, CSMotion* motion, Fmatrix& parent)
{
	CalculateAnimBone( bone, motion, parent );
    for (BoneIt b_it=bone->children.begin(); b_it!=bone->children.end(); b_it++)
    	CalculateAnim	(*b_it,motion,bone->_LTransform());
}

void CEditableObject::CalculateAnimation(CSMotion* motion)
{
	if (!m_Bones.empty())
		CalculateAnim(m_Bones.front(),motion,Fidentity);
}

static void CalculateRest(CBone* bone, Fmatrix& parent)
{
    Fmatrix& R	= bone->_RTransform();
    R.setXYZi	(bone->_RestRotate());
    R.c.set		(bone->_RestOffset());
    bone->_LRTransform() = R;
    R.mulA_43	(parent);
    bone->_RITransform().invert(bone->_RTransform());

    for (BoneIt b_it=bone->children.begin(); b_it!=bone->children.end(); b_it++)
    	CalculateRest	(*b_it,bone->_RTransform());
}

void CEditableObject::CalculateBindPose()
{
	if (!m_Bones.empty())
		CalculateRest(m_Bones.front(),Fidentity);
}

void CEditableObject::PrepareBones()
{
	if (m_Bones.empty())return;
	CBone* PARENT		= 0;
	BoneIt b_it;
    for (b_it=m_Bones.begin(); b_it!=m_Bones.end(); b_it++)
    {
    	(*b_it)->children.clear	();
        (*b_it)->parent			= NULL;
        BoneIt parent	= std::find_if(m_Bones.begin(),m_Bones.end(),fBoneNameEQ((*b_it)->ParentName()));
        if (parent==m_Bones.end()){
        	(*b_it)->SetParentName("");
            VERIFY2		(0==PARENT,"Invalid object. Have more than 1 parent.");
            PARENT		= *b_it;
        }else{
            BoneIt parent	= std::find_if(m_Bones.begin(),m_Bones.end(),fBoneNameEQ((*b_it)->ParentName()));
            CBone* tmp = (parent==m_Bones.end())?0:*parent;
            (*b_it)->parent	= tmp;
        }
    }
    std::sort(m_Bones.begin(),m_Bones.end(),pred_sort_B);
    for (b_it=m_Bones.begin(); b_it!=m_Bones.end(); b_it++){
        BoneIt parent	= std::find_if(m_Bones.begin(),m_Bones.end(),fBoneNameEQ((*b_it)->ParentName()));
        if (parent!=m_Bones.end()) (*parent)->children.push_back(*b_it);
    }
    u32 b_cnt			= m_Bones.size();
    m_Bones.clear		();
    fill_bones_by_parent(m_Bones,PARENT);

	u32 cnt_new 		= m_Bones.size();
    VERIFY				(b_cnt==cnt_new);
    for (b_it=m_Bones.begin(); b_it!=m_Bones.end(); b_it++)
        (*b_it)->SelfID		= b_it-m_Bones.begin();
    VERIFY(0==m_Bones.front()->parent);
    CalculateBindPose		();
}

BoneIt CEditableObject::FindBoneByNameIt(const char* name)
{
	return std::find_if(m_Bones.begin(),m_Bones.end(),fBoneNameEQ(name));
}

int CEditableObject::FindBoneByNameIdx(LPCSTR name)
{
	BoneIt b_it = FindBoneByNameIt(name);
    return (b_it==m_Bones.end())?-1:b_it-m_Bones.begin();
}

CBone* CEditableObject::FindBoneByName(const char* name)
{
	BoneIt b_it = FindBoneByNameIt(name);
    return (b_it==m_Bones.end())?0:*b_it;
}

int CEditableObject::GetRootBoneID()
{
    for (BoneIt b_it=m_Bones.begin(); b_it!=m_Bones.end(); b_it++)
    	if ((*b_it)->IsRoot()) return b_it-m_Bones.begin();
    THROW;
    return -1;
}

int CEditableObject::PartIDByName(LPCSTR name)
{
	for (BPIt it=m_BoneParts.begin(); it!=m_BoneParts.end(); it++)
    	if (it->alias==name) return it-m_BoneParts.begin();
    return -1;
}

shared_str CEditableObject::BoneNameByID(int id)
{
	VERIFY((id>=0)&&(id<(int)m_Bones.size()));
    return m_Bones[id]->Name();
}

u16	CEditableObject::GetBoneIndexByWMap(const char* wm_name)
{
	BoneIt bone = std::find_if(m_Bones.begin(),m_Bones.end(),fBoneWMNameEQ(wm_name));
    return (bone==m_Bones.end())?BI_NONE:(u16)(bone-m_Bones.begin());
}

u16 CEditableObject::BoneIDByName(shared_str name)
{
    for (int i = 0; i < m_Bones.size(); i++)
    {
        if (m_Bones[i]->Name() == name)
            return i;
    }
    return BI_NONE;
}

CSMotion* CEditableObject::ResetSAnimation(bool bGotoBindPose)
{
	CSMotion* M=m_ActiveSMotion;
	m_ActiveSMotion=0;
	if (bGotoBindPose)
	{
		for (BoneIt b_it=m_Bones.begin(); b_it!=m_Bones.end(); b_it++)
			(*b_it)->Reset();
		CalculateBindPose();
	}
	return M;
}

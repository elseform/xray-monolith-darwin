#include "stdafx.h"
#include "EditMesh.h"
#include "ui_main.h"

void CEditableMesh::FrustumPickFaces(const CFrustum& frustum, const Fmatrix& parent, U32Vec& fl)
{
	if (!m_Flags.is(flVisible)) return;

	Fvector p[3];
    bool bCulling=EPrefs->bp_cull;
	for(u32 p_id=0;p_id<m_FaceCount;p_id++){
        for( int k=0;k<3;++k)
        	parent.transform_tiny(p[k],m_Vertices[m_Faces[p_id].pv[k].pindex]);

        if (bCulling){
	        Fplane P; P.build(p[0],p[1],p[2]);
    	    if (P.classify(UI->CurrentView().m_Camera.GetPosition())<0) continue;
        }
        if (frustum.testPolyInside(p,3))
            fl.push_back(p_id);
    }
}

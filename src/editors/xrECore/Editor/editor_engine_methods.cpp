#include "stdafx.h"
#include "../../../xrEngine/ObjectAnimator.h"
#include "../../../xrEngine/envelope.h"
#include "../../../xrEngine/LightAnimLibrary.h"
#include "../../../xrEngine/Environment.h"
#include "d3dutils.h"
#include "ui_main.h"
#include "../../../Layers/xrRenderPC_R4/R_Backend_LOD.h"

static FvectorVec path_points;

void CObjectAnimator::DrawPath()
{
	if (!m_Current)
		return;

	float fps = m_Current->FPS();
	float min_t = (float)m_Current->FrameStart() / fps;
	float max_t = (float)m_Current->FrameEnd() / fps;
	Fvector T, r;
	u32 clr = 0xffffffff;
	path_points.clear();
	for (float t = min_t; (t < max_t) || fsimilar(t, max_t, EPS_L); t += 1.f / 30.f)
	{
		m_Current->_Evaluate(t, T, r);
		path_points.push_back(T);
	}

	EDevice->SetShader(EDevice->m_WireShader);
	RCache.set_xform_world(Fidentity);
	if (!path_points.empty())
		DU_impl.DrawPrimitiveL(D3DPT_LINESTRIP, path_points.size() - 1, &*path_points.begin(), path_points.size(), clr, true, false);

	CEnvelope* E = m_Current->Envelope();
	for (KeyIt k_it = E->keys.begin(); k_it != E->keys.end(); k_it++)
	{
		m_Current->_Evaluate((*k_it)->time, T, r);
		if (UI->CurrentView().m_Camera.GetPosition().distance_to_sqr(T) < 50.f * 50.f)
		{
			DU_impl.DrawCross(T, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, clr, false);
			string64 label;
			xr_sprintf(label, "K: %3.3f", (*k_it)->time);
			DU_impl.OutText(T, label, 0xffffffff, 0x00000000);
		}
	}
}

void ELightAnimLibrary::RemoveObject(LPCSTR _fname, EItemType type, bool& res)
{
	if (TYPE_FOLDER == type)
	{
		res = true;
		return;
	}
	if (TYPE_OBJECT == type)
	{
		LAItemIt it = FindItemI(_fname);
		if (it != Items.end())
		{
			xr_delete(*it);
			Items.erase(it);
			res = true;
			return;
		}
	}
	else
		THROW;
	res = false;
}

void ELightAnimLibrary::RenameObject(LPCSTR nm0, LPCSTR nm1, EItemType type)
{
	if (TYPE_FOLDER == type)
		return;
	if (TYPE_OBJECT == type)
	{
		CLAItem* I = FindItem(nm0);
		R_ASSERT(I);
		I->cName = nm1;
	}
}

R_LOD::R_LOD()
{
	unmap();
}

void R_LOD::set_LOD(float LOD)
{
	if (c_LOD)
	{
		float factor = clampr<float>(ceil(LOD * LOD * LOD * LOD * LOD * 8.0f), 1, 7);
		RCache.set_c(c_LOD, factor);
	}
}

void CEnvironment::ED_Reload()
{
	OnDeviceDestroy();
	OnDeviceCreate();
}

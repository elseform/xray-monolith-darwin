#include "stdafx.h"
#pragma hdrstop

#include "Blender.h"

//////////////////////////////////////////////////////////////////////
#include "blender_clsid.h"
IC bool p_sort(IBlender* A, IBlender* B)
{
	return stricmp(A->getComment(), B->getComment()) < 0;
}

#if defined(__BORLANDC__) || !defined(_MSC_VER)
	#define TYPES_EQUAL(A,B) (typeid(A) == typeid(B))
#else
#define TYPES_EQUAL(A,B) (typeid(A).raw_name() == typeid(B).raw_name())
#endif

void IBlender::CreatePalette(xr_vector<IBlender*>& palette)
{
	// Create palette itself
	R_ASSERT(palette.empty());
	palette.push_back(Create(B_DEFAULT));
	palette.push_back(Create(B_DEFAULT_AREF));
	palette.push_back(Create(B_VERT));
	palette.push_back(Create(B_VERT_AREF));
	palette.push_back(Create(B_SCREEN_SET));
	palette.push_back(Create(B_SCREEN_GRAY));
	palette.push_back(Create(B_EDITOR_WIRE));
	palette.push_back(Create(B_EDITOR_SEL));
	palette.push_back(Create(B_LIGHT));
	palette.push_back(Create(B_LaEmB));
	palette.push_back(Create(B_LmEbB));
	palette.push_back(Create(B_BmmD));
	palette.push_back(Create(B_B));
	palette.push_back(Create(B_SHADOW_WORLD));
	palette.push_back(Create(B_BLUR));
	palette.push_back(Create(B_MODEL));
	palette.push_back(Create(B_MODEL_EbB));
	palette.push_back(Create(B_DETAIL));
	palette.push_back(Create(B_TREE));
	palette.push_back(Create(B_PARTICLE));

	// Remove duplicated classes (some of them are really the same in different renderers)
	for (u32 i = 0; i < palette.size(); i++)
	{
		IBlender* A = palette[i];
		for (u32 j = i + 1; j < palette.size(); j++)
		{
			IBlender* B = palette[j];
			if (TYPES_EQUAL(*A, *B))
			{
				xr_delete(palette[j]);
				j--;
			}
		}
	}

	// Sort by desc and return
	std::sort(palette.begin(), palette.end(), p_sort);
}

#ifndef _EDITOR
// Engine
#include "../../../xrEngine/render.h"

IBlender* IBlender::Create(CLASS_ID cls)
{
	return ::RImplementation.blender_create(cls);
}

void IBlender::Destroy(IBlender*& B)
{
	::RImplementation.blender_destroy(B);
}
#else

// Editor. DX11 classes that compile into xrECore. R1-only blenders are not in this tree.
#include "blender_screen_set.h"
#include "blender_editor_wire.h"
#include "blender_editor_selection.h"
#include "blender_particle.h"

IBlender*	IBlender::Create	(CLASS_ID cls)
{	
	switch (cls)
	{
	case B_SCREEN_SET:		return xr_new<CBlender_Screen_SET>();	
	case B_EDITOR_WIRE:		return xr_new<CBlender_Editor_Wire>();	
	case B_EDITOR_SEL:		return xr_new<CBlender_Editor_Selection>();
	case B_PARTICLE:		return xr_new<CBlender_Particle>();	
	}
	return 0;
}
void		IBlender::Destroy	(IBlender*& B)
{
	xr_delete	(B);
}
#endif

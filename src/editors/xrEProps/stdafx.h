#pragma once

#ifdef _WIN32
#ifdef XREPROPS_EXPORTS
#define XREPROPS_API __declspec(dllexport)
#else
#define XREPROPS_API __declspec(dllimport)
#endif
#else
#define XREPROPS_API
#endif

#define smart_cast dynamic_cast

#ifndef ENGINE_API
#define ENGINE_API
#endif
#ifndef ECORE_API
#define ECORE_API
#endif
#ifndef DLL_API
#define DLL_API
#endif

#include <limits>
#include "../../xrCore/xrCore.h"

namespace Platform
{
	inline xr_string ANSI_TO_UTF8(const xr_string& ansi) { return ansi; }
	inline xr_string UTF8_to_CP1251(xr_string const& utf8) { return utf8; }
}

inline void not_implemented()
{
	R_ASSERT(0);
}

#include "../xrEUI/stdafx.h"
#include "../xrEUI/imgui_user.h"
#include "../Public/xrEProps.h"
#include "ChooseTypes.H"
#include "FolderLib.h"
#include "Tree/Base/UITreeItem.h"
#include "ItemListHelper.h"
#include "UITextForm.h"
#include "UINumericVectorForm.h"
#include "Tree/Properties/UIPropertiesItem.h"
#include "Tree/Properties/UIPropertiesForm.h"
#include "Tree/ItemList/UIItemListForm.h"
#include "Tree/Choose/UIChooseFormItem.h"
#include "Tree/Choose/UIChooseForm.h"
#include "UIKeyPressForm.h"
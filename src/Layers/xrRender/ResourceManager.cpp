
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "xrRender_console.h"
#pragma hdrstop

#pragma warning(disable:4995)
#include <d3dx9.h>
#pragma warning(default:4995)

#include "ResourceManager.h"
#include "tss.h"
#include "blenders\blender.h"
#include "blenders\blender_recorder.h"
#include "../../xrCore/_thread_types.h"

//	Already defined in Texture.cpp
void fix_texture_name(LPSTR fn);

/*
void fix_texture_name(LPSTR fn)
{
	LPSTR _ext = strext(fn);
	if(  _ext					&&
	  (0==stricmp(_ext,".tga")	||
		0==stricmp(_ext,".dds")	||
		0==stricmp(_ext,".bmp")	||
		0==stricmp(_ext,".ogm")	) )
		*_ext = 0;
}
*/
//--------------------------------------------------------------------------------------------------------------
template <class T>
BOOL reclaim(xr_vector<T*>& vec, const T* ptr)
{
	typename xr_vector<T*>::iterator it = vec.begin();
	typename xr_vector<T*>::iterator end = vec.end();
	for (; it != end; it++)
		if (*it == ptr)
		{
			vec.erase(it);
			return TRUE;
		}
	return FALSE;
}

//--------------------------------------------------------------------------------------------------------------
IBlender* CResourceManager::_GetBlender(LPCSTR Name)
{
	R_ASSERT(Name && Name[0]);

	LPSTR N = LPSTR(Name);
	map_Blender::iterator I = m_blenders.find(N);
#ifdef _EDITOR
	if (I==m_blenders.end())	return 0;
#else
	//	TODO: DX10: When all shaders are ready switch to common path
#if defined(USE_DX11)
	if (I == m_blenders.end())
	{
		Msg("DX10: Shader '%s' not found in library.", Name);
		return 0;
	}
#endif
	if (I == m_blenders.end())
	{
		Debug.fatal(DEBUG_INFO, "Shader '%s' not found in library.", Name);
		return 0;
	}
#endif
	else return I->second;
}

IBlender* CResourceManager::_FindBlender(LPCSTR Name)
{
	if (!(Name && Name[0])) return 0;

	LPSTR N = LPSTR(Name);
	map_Blender::iterator I = m_blenders.find(N);
	if (I == m_blenders.end()) return 0;
	else return I->second;
}

void CResourceManager::ED_UpdateBlender(LPCSTR Name, IBlender* data)
{
	LPSTR N = LPSTR(Name);
	map_Blender::iterator I = m_blenders.find(N);
	if (I != m_blenders.end())
	{
		R_ASSERT(data->getDescription().CLS == I->second->getDescription().CLS);
		xr_delete(I->second);
		I->second = data;
	}
	else
	{
		m_blenders.insert(mk_pair(xr_strdup(Name), data));
	}
}

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
void CResourceManager::_ParseList(sh_list& dest, LPCSTR names)
{
	if (0 == names || 0 == names[0])
		names = "$null";

	ZeroMemory(&dest, sizeof(dest));
	char* P = (char*)names;
	svector<char, 128> N;

	while (*P)
	{
		if (*P == ',')
		{
			// flush
			N.push_back(0);
			strlwr(N.begin());

			fix_texture_name(N.begin());
			//. andy			if (strext(N.begin())) *strext(N.begin())=0;
			dest.push_back(N.begin());
			N.clear();
		}
		else
		{
			N.push_back(*P);
		}
		P++;
	}
	if (N.size())
	{
		// flush
		N.push_back(0);
		strlwr(N.begin());

		fix_texture_name(N.begin());
		//. andy		if (strext(N.begin())) *strext(N.begin())=0;
		dest.push_back(N.begin());
	}
}

ShaderElement* CResourceManager::_CreateElement(ShaderElement& S)
{
	if (S.passes.empty()) return 0;

	xrCriticalSectionGuard guard(creationGuard);

	// Search equal in shaders array
	for (u32 it = 0; it < v_elements.size(); it++)
		if (S.equal(*(v_elements[it]))) return v_elements[it];

	// Create _new_ entry
	ShaderElement* N = xr_new<ShaderElement>(S);
	//N->_copy(S);
	N->dwFlags |= xr_resource_flagged::RF_REGISTERED;
	v_elements.push_back(N);
	return N;
}

void CResourceManager::_DeleteElement(const ShaderElement* S)
{
	xrCriticalSectionGuard guard(creationGuard);
	if (0 == (S->dwFlags & xr_resource_flagged::RF_REGISTERED)) return;
	if (reclaim(v_elements, S)) return;
	Msg("! ERROR: Failed to find compiled 'shader-element'");
}

Shader* CResourceManager::_cpp_Create(IBlender* B, LPCSTR s_shader, LPCSTR s_textures, LPCSTR s_constants,
                                      LPCSTR s_matrices)
{
	xrCriticalSectionGuard guard(creationGuard);

	CBlender_Compile C;
	Shader S;

	//.
	// if (strstr(s_shader,"transparent"))	__asm int 3;

	// Access to template
	C.BT = B;
	C.bEditor = FALSE;
	C.bDetail = FALSE;

#if defined(USE_DX11)
	C.HudElement = false;
#endif

#ifdef _EDITOR
	if (!C.BT)			{ ELog.Msg(mtError,"Can't find shader '%s'",s_shader); return 0; }
	C.bEditor			= TRUE;
#endif

	// Parse names
	_ParseList(C.L_textures, s_textures);
	_ParseList(C.L_constants, s_constants);
	_ParseList(C.L_matrices, s_matrices);

#if defined(USE_DX11) && !defined(_EDITOR)
	if (::Render->hud_loading && RImplementation.o.ssfx_core)
	{
		C.HudElement = true;
	}
#endif

	// Compile element	(LOD0 - HQ)
	{
		C.iElement = 0;
		C.bDetail = m_textures_description.GetDetailTexture(C.L_textures[0], C.detail_texture, C.detail_scaler);
		//.		C.bDetail			= _GetDetailTexture(*C.L_textures[0],C.detail_texture,C.detail_scaler);
		ShaderElement E;
		C._cpp_Compile(&E);
		S.E[0] = _CreateElement(E);
	}

	// Compile element	(LOD1)
	{
		C.iElement = 1;
		//.		C.bDetail			= _GetDetailTexture(*C.L_textures[0],C.detail_texture,C.detail_scaler);
		C.bDetail = m_textures_description.GetDetailTexture(C.L_textures[0], C.detail_texture, C.detail_scaler);
		ShaderElement E;
		C._cpp_Compile(&E);
		S.E[1] = _CreateElement(E);
	}

	// Compile element
	{
		C.iElement = 2;
		C.bDetail = FALSE;
		ShaderElement E;
		C._cpp_Compile(&E);
		S.E[2] = _CreateElement(E);
	}

	// Compile element
	{
		C.iElement = 3;
		C.bDetail = FALSE;
		ShaderElement E;
		C._cpp_Compile(&E);
		S.E[3] = _CreateElement(E);
	}

	// Compile element
	{
		C.iElement = 4;
		C.bDetail = TRUE; //.$$$ HACK :)
		ShaderElement E;
		C._cpp_Compile(&E);
		S.E[4] = _CreateElement(E);
	}

	// Compile element
	{
		C.iElement = 5;
		C.bDetail = FALSE;
		ShaderElement E;
		C._cpp_Compile(&E);
		S.E[5] = _CreateElement(E);
	}

	// Hacky way to remove from the HUD mask transparent stuff. ( Let's try something better later... )
	if (::Render->hud_loading)
	{
		if (strstr(s_shader, "lens"))
			S.E[0]->passes[0]->ps->hud_disabled = TRUE;
	}

	// Search equal in shaders array
	for (u32 it = 0; it < v_shaders.size(); it++)
		if (S.equal(v_shaders[it])) return v_shaders[it];

	// Create _new_ entry
	Shader* ResultShader = _CreateShader(&S);
	return ResultShader;
}

Shader* CResourceManager::_cpp_Create(LPCSTR s_shader, LPCSTR s_textures, LPCSTR s_constants, LPCSTR s_matrices)
{
	//#ifndef DEDICATED_SERVER
#ifndef _EDITOR
	if (!g_dedicated_server)
#endif
	{
		//	TODO: DX10: When all shaders are ready switch to common path
#if defined(USE_DX11)
		IBlender* pBlender = _GetBlender(s_shader ? s_shader : "null");
		if (!pBlender) return NULL;
		return _cpp_Create(pBlender, s_shader, s_textures, s_constants, s_matrices);
#else
		return _cpp_Create(_GetBlender(s_shader ? s_shader : "null"), s_shader, s_textures, s_constants, s_matrices);
#endif
		//#else
	}
#ifndef _EDITOR
	else
#endif
	{
		return NULL;
	}
	//#endif
}

Shader* CResourceManager::Create(IBlender* B, LPCSTR s_shader, LPCSTR s_textures, LPCSTR s_constants, LPCSTR s_matrices)
{
	//#ifndef DEDICATED_SERVER
#ifndef _EDITOR
	if (!g_dedicated_server)
#endif
	{
		return _cpp_Create(B, s_shader, s_textures, s_constants, s_matrices);
		//#else
	}
#ifndef _EDITOR
	else
#endif
	{
		return NULL;
		//#endif
	}
}

Shader* CResourceManager::Create(LPCSTR s_shader, LPCSTR s_textures, LPCSTR s_constants, LPCSTR s_matrices)
{
	//#ifndef DEDICATED_SERVER
#ifndef _EDITOR
	if (!g_dedicated_server)
#endif
	{
		//	TODO: DX10: When all shaders are ready switch to common path
#if defined(USE_DX11)
		if (_lua_HasShader(s_shader))
			return _lua_Create(s_shader, s_textures);
		else
		{
			Shader* pShader = _cpp_Create(s_shader, s_textures, s_constants, s_matrices);
			if (pShader)
				return pShader;
			else
			{
				if (_lua_HasShader("stub_default"))
					return _lua_Create("stub_default", s_textures);
				else
				{
					FATAL("Can't find stub_default.s");
					return 0;
				}
			}
		}
#else
#ifndef _EDITOR
		if (_lua_HasShader(s_shader))
			return _lua_Create(s_shader, s_textures);
		else
#endif
			return _cpp_Create(s_shader, s_textures, s_constants, s_matrices);
#endif
	}
		//#else
#ifndef _EDITOR
	else
#endif
	{
		return NULL;
	}
	//#endif
}

void CResourceManager::Delete(const Shader* S)
{
	if (0 == (S->dwFlags & xr_resource_flagged::RF_REGISTERED))
		return;

	xrCriticalSectionGuard guard(creationGuard);

	if (reclaim(v_shaders, S))
		return;

	Msg("! ERROR: Failed to find complete shader");
}

void CResourceManager::DeferredUpload()
{
	PROF_EVENT("CResourceManager::DeferredUpload", PROF_CAT(Streaming));
	if (!RDEVICE.b_is_Ready) return;

	Msg("CResourceManager::DeferredUpload -> START, size = %d", m_textures.size());

	CTimer timer;
	timer.Start();

	// Snapshot the pointers under creationGuard so this walk doesn't run
	// concurrently with _CreateTexture's insert into the same std::map, then
	// release the lock before running Load() across PPL worker threads (some
	// of which may themselves need creationGuard, e.g. via _CreateTexture).
	xr_vector<CTexture*> textures;
	{
		xrCriticalSectionGuard guard(creationGuard);
		textures.reserve(m_textures.size());
		for (auto& pair : m_textures)
			textures.push_back(pair.second);
	}

	const DWORD this_thread_id = GetCurrentThreadId();
	xr_parallel_foreach(textures.begin(), textures.end(), [this_thread_id](CTexture* texture)
	{
		if (this_thread_id != GetCurrentThreadId()) { PROF_THREAD("X-Ray PPL Thread") }
		texture->Load();
	});

	Msg("texture loading time: %d", timer.GetElapsed_ms());
}

void CResourceManager::DeferredUnload()
{
	if (!RDEVICE.b_is_Ready)
		return;

	xr_vector<CTexture*> textures;
	{
		xrCriticalSectionGuard guard(creationGuard);
		textures.reserve(m_textures.size());
		for (auto& pair : m_textures)
			textures.push_back(pair.second);
	}

	xr_parallel_foreach(textures.begin(), textures.end(), [](CTexture* texture)
	{
		texture->Unload();
	});
}

extern xr_task_group textures_load_tasks;

// Finish queued texture loads. Callers must not hold creationGuard: a load job may
// need it, and the job's own reference is what keeps its texture alive until then.
void CResourceManager::WaitTextureLoads()
{
	textures_load_tasks.wait();
}

void CResourceManager::UnloadAllTexturesOnLevelUnload()
{
	if (!RDEVICE.b_is_Ready)
		return;

	// A load still queued would otherwise reload its texture after this pass.
	WaitTextureLoads();

    xrCriticalSectionGuard guard(creationGuard);

    xr_vector<CTexture*> textures_to_unload;
    textures_to_unload.reserve(m_textures.size());

    for (const auto& pair : m_textures)
    {
        CTexture* texture = pair.second;
        if (!texture)
            continue;

        if (texture->flags.bUser)
            continue;

        // Keep $ textures alive since they are bound to runtime render targets or other important parts
        if (strstr(*texture->cName, "$"))
            continue;

        // Keep UI textures
        LPCSTR name = pair.first;
        if (strncmp(name, "ui\\", 3) == 0 || strncmp(name, "ui/", 3) == 0)
            continue;

        textures_to_unload.push_back(texture);
    }

    for (CTexture* texture : textures_to_unload)
        texture->Unload();
}

#ifdef _EDITOR
void	CResourceManager::ED_UpdateTextures(AStringVec* names)
{
	// 1. Unload
	if (names){
		for (u32 nid=0; nid<names->size(); nid++)
		{
			map_TextureIt I = m_textures.find	((*names)[nid].c_str());
			if (I!=m_textures.end())	I->second->Unload();
		}
	}else{
		for (map_TextureIt t=m_textures.begin(); t!=m_textures.end(); t++)
			t->second->Unload();
	}

	// 2. Load
	// DeferredUpload	();
}
#endif

Shader* CResourceManager::_CreateShader(Shader* InShader)
{
	xrCriticalSectionGuard guard(creationGuard);

	// Search equal in shaders array
	for (Shader* it : v_shaders)
	{
		if (InShader->equal(it))
			return it;
	}

	// Create _new_ entry
	Shader* N = xr_new<Shader>(*InShader);
	//N->_copy(*InShader);
	N->dwFlags |= xr_resource_flagged::RF_REGISTERED;
	v_shaders.push_back(N);

	return N;
}

void CResourceManager::_GetMemoryUsage(u32& m_base, u32& c_base, u32& m_lmaps, u32& c_lmaps)
{
	m_base = c_base = m_lmaps = c_lmaps = 0;

	map_Texture::iterator I = m_textures.begin();
	map_Texture::iterator E = m_textures.end();
	for (; I != E; I++)
	{
		u32 m = I->second->flags.MemoryUsage;
		if (strstr(I->first, "lmap"))
		{
			c_lmaps ++;
			m_lmaps += m;
		}
		else
		{
			c_base ++;
			m_base += m;
		}
	}
}

void CResourceManager::_DumpMemoryUsage()
{
	xr_multimap<u32, std::pair<u32, shared_str>> mtex;

	// sort
	{
		map_Texture::iterator I = m_textures.begin();
		map_Texture::iterator E = m_textures.end();
		for (; I != E; I++)
		{
			u32 m = I->second->flags.MemoryUsage;
			shared_str n = I->second->cName;
			mtex.insert(mk_pair(m, mk_pair(I->second->dwReference.load(std::memory_order_relaxed), n)));
		}
	}

	// dump
	{
		xr_multimap<u32, std::pair<u32, shared_str>>::iterator I = mtex.begin();
		xr_multimap<u32, std::pair<u32, shared_str>>::iterator E = mtex.end();
		for (; I != E; I++)
			Msg("* %4.1f : [%4d] %s", float(I->first) / 1024.f, I->second.first, I->second.second.c_str());
	}
}

void CResourceManager::Evict()
{
	//	TODO: DX10: check if we really need this method
#if !defined(USE_DX11)
	CHK_DX(HW.pDevice->EvictManagedResources());
#endif
}

#if defined(__APPLE__) && defined(USE_DX11)
#include <dispatch/dispatch.h>
#include "../../xrEngine/darwin/xr_memory.h"
#include "dxRenderDeviceRender.h"

// Darwin: unified memory, so eviction only helps when macOS itself is short of
// memory. A memory-pressure source requests one sweep of the texture registry per
// event; the render thread performs it in batches between frames.
namespace
{
std::atomic<int> s_pressure_level{0};     // 0 normal, 1 warning, 2 critical
std::atomic<int> s_sweep_requested{0}; // highest pending severity
bool s_sweeping = false;
unsigned s_completed_sweeps = 0;

void RequestPressureSweep(int level)
{
    int pending = s_sweep_requested.load(std::memory_order_relaxed);
    while (pending < level && !s_sweep_requested.compare_exchange_weak(pending, level,
        std::memory_order_release, std::memory_order_relaxed)) {}
}

void StartPressureSource()
{
	static dispatch_source_t source = nullptr;
	if (source)
		return;
	source = dispatch_source_create(DISPATCH_SOURCE_TYPE_MEMORYPRESSURE, 0,
		DISPATCH_MEMORYPRESSURE_NORMAL | DISPATCH_MEMORYPRESSURE_WARN | DISPATCH_MEMORYPRESSURE_CRITICAL,
		dispatch_get_global_queue(QOS_CLASS_UTILITY, 0));
	if (!source)
		return;
	dispatch_source_set_event_handler(source, ^{
		const uintptr_t status = dispatch_source_get_data(source);
		const int level = (status & DISPATCH_MEMORYPRESSURE_CRITICAL) ? 2 :
			(status & DISPATCH_MEMORYPRESSURE_WARN) ? 1 : 0;
		s_pressure_level.store(level, std::memory_order_relaxed);
		if (level)
			RequestPressureSweep(level);
	});
	dispatch_resume(source);
}
}

const char* xr_memory_pressure_name(int level)
{
    return level >= 2 ? "critical" : level == 1 ? "warning" : "normal";
}

void CResourceManager::TextureMemoryTotals(XrTextureMemory& memory)
{
    xrCriticalSectionGuard guard(creationGuard);
    for (const auto& entry : m_textures)
    {
        const CTexture* tex = entry.second;
        if (tex->flags.bLoaded)
        {
            ++memory.loaded;
            memory.loaded_bytes += tex->flags.MemoryUsage;
        }
        else
        {
            ++memory.unloaded;
            memory.unloaded_bytes += tex->unloadedMemoryUsage;
        }
    }
}

XrTextureMemory xr_texture_memory(bool count_textures)
{
    StartPressureSource();
    XrTextureMemory memory;
    memory.pressure = s_pressure_level.load(std::memory_order_relaxed);
    memory.eviction = ps_r__tex_evict_enabled != 0;
    memory.sweeping = s_sweeping || s_sweep_requested.load(std::memory_order_acquire);
    memory.completed_sweeps = s_completed_sweeps;
    memory.age_s = ps_r__tex_evict_age_sec;
    memory.batch = ps_r__tex_evict_batch_size;
    memory.no_ram = ps_r__common_flags.test(RFLAG_NO_RAM_TEXTURES);
#ifdef _EDITOR
    auto* resources = EDevice ? EDevice->Resources : nullptr;
#else
    auto* resources = dxRenderDeviceRender::Instance().Resources;
#endif
    if (count_textures && resources)
        resources->TextureMemoryTotals(memory);
    return memory;
}

void CResourceManager::EvictStalledTextures()
{
    if (!ps_r__tex_evict_enabled)
    {
        s_sweeping = false;
        s_sweep_requested.exchange(0, std::memory_order_acquire);
        return;
    }
    StartPressureSource();

    static int sweep_level = 0;
    static double footprint_before = -1;
	static xr_string s_cursor;
	static u32 s_released = 0, s_released_kb = 0;
	if (!s_sweeping)
	{
        sweep_level = s_sweep_requested.exchange(0, std::memory_order_acquire);
        if (!sweep_level)
            return;
		s_sweeping = true;
		s_cursor.clear();
        s_released = s_released_kb = 0;
        footprint_before = xr_memory_footprint_mb();
    }
    if (!RDEVICE.b_is_Ready)
		return;

	const int level = sweep_level;
	const u32 now = RDEVICE.dwTimeContinual;
	const u32 max_age_ms = (u32)ps_r__tex_evict_age_sec * 1000;
	const u32 batch_size = (u32)ps_r__tex_evict_batch_size;

	xrCriticalSectionGuard guard(creationGuard);
	map_Texture::iterator I = s_cursor.empty() ? m_textures.begin() : m_textures.lower_bound(s_cursor.c_str());
	for (u32 scanned = 0; I != m_textures.end() && scanned < batch_size; ++I, ++scanned)
	{
		CTexture* tex = I->second;
		LPCSTR name = I->first;
		if (!tex->flags.bLoaded || tex->flags.bUser || tex->bNoEvict || tex->loadQueued.load(std::memory_order_acquire))
			continue;
		if (strchr(name, '$') || strncmp(name, "ui\\", 3) == 0 || strncmp(name, "ui/", 3) == 0)
			continue;
		// Unreferenced textures (prefetched, or whose owners are gone) go at any
		// pressure. Textures a live material still references go only at critical
		// pressure and only when not drawn for r__tex_evict_age_sec; they reload on
		// their next bind and can show blank until that load completes.
		const u32 refs = tex->dwReference.load(std::memory_order_relaxed);
		if (refs > 1 || (refs == 1 && (level < 2 || now - tex->dwLastUsedMs < max_age_ms)))
			continue;
		s_released_kb += tex->flags.MemoryUsage / 1024;
		tex->Unload();
		++s_released;
	}
	if (I != m_textures.end())
	{
		s_cursor = I->first;
		return;
	}
	s_sweeping = false;
    ++s_completed_sweeps;
    Msg("* [TexEvict] memory pressure %s: released %u textures, %u KB footprint_before_mb=%.3f footprint_after_mb=%.3f frame=%u sweep=%u",
        xr_memory_pressure_name(level), s_released, s_released_kb, footprint_before, xr_memory_footprint_mb(),
        RDEVICE.dwFrame, s_completed_sweeps);
}
#else
void CResourceManager::EvictStalledTextures() {
#if defined(USE_DX11)
  if (!ps_r__tex_evict_enabled)
    return;
#ifdef DEBUG
  Msg("* [TexEvict] pass called, frame=%u", RDEVICE.dwFrame);
#endif // DEBUG
  if (!RDEVICE.b_is_Ready)
    return;

  u32 cur_frame = RDEVICE.dwFrame;
  u32 max_age   = (u32)ps_r__tex_evict_age_frames;
#ifdef DEBUG
  u32 evicted      = 0;
  u32 evicted_kb   = 0;
  u32 skip_user    = 0;
  u32 skip_name    = 0;
  u32 skip_unloaded = 0;
  u32 skip_refs    = 0;
  u32 skip_recent  = 0;
#endif // DEBUG

  static xr_string s_evict_cursor;
  const u32 batch_size = (u32)ps_r__tex_evict_batch_size;

  creationGuard.Enter();

  map_Texture::iterator I;
  if (s_evict_cursor.empty()) {
    I = m_textures.begin();
  } else {
    I = m_textures.lower_bound(s_evict_cursor.c_str());
    if (I == m_textures.end())
      I = m_textures.begin();
  }

  u32 scanned = 0;
  for (; I != m_textures.end() && scanned < batch_size; ++I, ++scanned) {
    CTexture *tex = I->second;
    if (tex->flags.bUser || tex->bNoEvict) {
#ifdef DEBUG
      skip_user++;
#endif // DEBUG
      continue;
    }
    if (tex->cName.size() && strstr(tex->cName.c_str(), "$user$")) {
#ifdef DEBUG
      skip_user++;
#endif // DEBUG
      continue;
    }
    if (tex->cName.size() && strstr(tex->cName.c_str(), "$null")) {
#ifdef DEBUG
      skip_user++;
#endif // DEBUG
      continue;
    }
    if (!tex->flags.bLoaded) {
#ifdef DEBUG
      skip_unloaded++;
#endif // DEBUG
      continue;
    }
    // UI textures — PDA, inventory icons, etc. — must never be evicted
    LPCSTR name = I->first;
    if (strncmp(name, "ui\\", 3) == 0 || strncmp(name, "ui/", 3) == 0) {
#ifdef DEBUG
      skip_name++;
#endif // DEBUG
      continue;
    }
    if (tex->dwReference.load(std::memory_order_relaxed) > 1) {
#ifdef DEBUG
      u32 refs = tex->dwReference.load(std::memory_order_relaxed);
      if (refs > 2)
        Msg("* [TexEvict] stuck: [%4d] %s", refs, tex->cName.c_str());
      skip_refs++;
#endif // DEBUG
      continue;
    }
    if (cur_frame - tex->dwLastUsedFrame < max_age) {
#ifdef DEBUG
      skip_recent++;
#endif // DEBUG
      continue;
    }

#ifdef DEBUG
    evicted_kb += tex->flags.MemoryUsage / 1024;
#endif // DEBUG
    tex->Unload();
#ifdef DEBUG
    evicted++;
#endif // DEBUG
  }

  s_evict_cursor = (I != m_textures.end()) ? xr_string(I->first) : xr_string();

  creationGuard.Leave();

#ifdef DEBUG
  Msg("* [TexEvict] frame=%u total=%u scanned=%u evicted=%u skip_user=%u "
      "skip_name=%u skip_unloaded=%u skip_refs=%u skip_recent=%u freed_kb=%u",
      cur_frame, (u32)m_textures.size(), scanned, evicted, skip_user, skip_name,
      skip_unloaded, skip_refs, skip_recent, evicted_kb);
#endif // DEBUG
#endif
}
#endif // __APPLE__ && USE_DX11


/*
BOOL	CResourceManager::_GetDetailTexture(LPCSTR Name,LPCSTR& T, R_constant_setup* &CS)
{
	LPSTR N = LPSTR(Name);
	map_TD::iterator I = m_td.find	(N);
	if (I!=m_td.end())
	{
		T	= I->second.T;
		CS	= I->second.cs;
		return TRUE;
	} else {
		return FALSE;
	}
}*/

#include "stdafx.h"
#include "spectrum.h"
#include "xrUITheme.h"
#include "ImGuizmo.h"
#include "imgui_internal.h"
#include "../../Include/xrRender/ImGuiRender.h"
#include "../../xrEngine/imgui_compressed_fonts.h"

XREUI_API XrUIManager* GUIManager = nullptr;

#define _game_fonts_ "$game_fonts$"

XrUIManager::XrUIManager()
{
}

XrUIManager::~XrUIManager()
{
}

xr_map<xr_string, ImFont*> FontsStorage;
xr_string ImCurrentFont;
xr_vector<xr_string> LazyFonts; 

void LoadImGuiFont(const char* Font)
{
	LazyFonts.push_back(Font);
}

void LoadImGuiFontBase(const char* Font, float scale)
{
	string_path FullPath;
	xr_string FixFontName = "editors\\" + xr_string(Font);
	FS.update_path(FullPath, _game_fonts_, FixFontName.data());
	ImFontConfig FontConfig = {};
	FontConfig.OversampleH = 3;

	if (FS.exist(FullPath))
	{
		if (FontsStorage.find(Font) == FontsStorage.end())
		{
			FontsStorage[Font] = ImGui::GetIO().Fonts->AddFontFromFileTTF(xr_native_path(FullPath), scale * 14.0f, &FontConfig, ImGui::GetIO().Fonts->GetGlyphRangesCyrillic());
		}

		ImCurrentFont = Font;
	}
}

void XrUIManager::Initialize(HWND hWnd, void* device, const char* ini_path)
{
	ImGui::SetAllocatorFunctions(
		[](size_t size, void*) { return xr_malloc(size); },
		[](void* ptr, void*) { xr_free(ptr); }
	);
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();

	ImGuiIO& io = ImGui::GetIO();
	if (ini_path && ini_path[0])
	{
		xr_strcpy(m_name_ini, ini_path);
		io.IniFilename = m_name_ini;
	}
	io.ConfigWindowsMoveFromTitleBarOnly = true;

	CUIThemeManager::Get().InitDefault();
	Push(&CUIThemeManager::Get(), false);

#ifdef _WIN32
	const HDC screen = GetDC(nullptr);
	m_ScaleDpi = GetDeviceCaps(screen, LOGPIXELSX) / 96.f;
	ReleaseDC(nullptr, screen);
#else
	m_ScaleDpi = 1.0f;
#endif

	ImFont* defaultFont = xr_imgui_add_embedded_fonts(io);
	R_ASSERT(defaultFont);
	FontsStorage["$default"] = defaultFont;
	FontsStorage["_fa"] = defaultFont;
	ImCurrentFont = "$default";

	FS_FileSet Files;
	string_path Fonts = {};
	FS.update_path(Fonts, _game_fonts_, "editors\\");
	FS.file_list(Files, Fonts, FS_ListFiles, "*.ttf");

	auto OldFont = ImCurrentFont;
	for (auto& File : Files)
	{
		xr_string FileName = File.name;
		size_t pos = FileName.find_last_of("\\/");
		if (pos != xr_string::npos) FileName = FileName.substr(pos + 1);
		LoadImGuiFontBase(FileName.c_str(), m_ScaleDpi);
	}

	if (!OldFont.empty())
	{
		ImCurrentFont = OldFont;
	}

	string_path fontPath;
	if (FS.exist(fontPath, "$game_textures$", "fonts\\"))
	{
		FS_FileSet fset;
		FS.file_list(fset, fontPath, FS_ListFiles, "*.ttf,*.otf");
		for (FS_FileSet::iterator it = fset.begin(); it != fset.end(); ++it)
		{
			LPCSTR _name = it->name.c_str();
			string_path _fn;
			strconcat(sizeof(_fn), _fn, fontPath, _name);
			if (char* ext = strext(_name))
				*ext = 0;
			if (FontsStorage.find(_name) != FontsStorage.end())
				continue;
			if (!FS.exist(_fn))
				continue;
			ImFontConfig extra = {};
			extra.OversampleH = 2;
			ImFont* extraFont = io.Fonts->AddFontFromFileTTF(
				xr_native_path(_fn), m_ScaleDpi * xrImGuiFontSize, &extra,
				io.Fonts->GetGlyphRangesCyrillic());
			if (extraFont)
				FontsStorage[_name] = extraFont;
		}
	}

	io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	m_imgui_context = ImGui::GetCurrentContext();
}

void XrUIManager::Destroy()
{
	FontsStorage.clear();
	LazyFonts.clear();
	ImCurrentFont.clear();
	ImGui::DestroyContext();
	m_imgui_context = nullptr;
}

bool XrUIManager::ProcessEvent(void* Event)
{
	return true;
}

void XrUIManager::BeginFrame()
{
	for (auto str : LazyFonts)
	{
		LoadImGuiFontBase(str.c_str(), m_ScaleDpi);
	}

	LazyFonts.clear();
}

void XrUIManager::EndFrame()
{
	ImGui::Render();
	if (m_pRender)
	{
		m_pRender->Render(ImGui::GetDrawData());
	}

	for (size_t i = m_UIArray.size(); i > 0; i--)
	{
		if (m_UIArray[i - 1]->IsClosed())
		{
			if (!m_UIArray[i - 1]->Flags.test(IEditorWnd::F_NoDelete))
			{
				xr_delete(m_UIArray[i - 1]);
			}
			m_UIArray.erase(m_UIArray.begin() + (i - 1));
			i = m_UIArray.size();
			if (i == 0) return;
		}
	}
}

void XrUIManager::MDIUpdate()
{
	ImGuiIO& io = ImGui::GetIO();
	if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
	{
		ImGui::UpdatePlatformWindows();
		ImGui::RenderPlatformWindowsDefault();
	}
}

void XrUIManager::ResetBegin()
{
	for (auto Ptr : m_UIArray)
	{
		Ptr->ResetBegin();
	}
}

void XrUIManager::ResetEnd(void* NewDevice)
{
	for (auto Ptr : m_UIArray)
	{
		Ptr->ResetEnd();
	}
}

void XrUIManager::OnDrawUI()
{
}

void XrUIManager::ApplyShortCutInput(DWORD Key)
{
	if (ImGui::GetIO().WantTextInput) return;

	int ShiftState = ssNone;

	if (ImGui::GetIO().KeyShift) ShiftState |= ssShift;
	if (ImGui::GetIO().KeyCtrl) ShiftState |= ssCtrl;
	if (ImGui::GetIO().KeyAlt) ShiftState |= ssAlt;

	if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) ShiftState |= ssLeft;
	if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) ShiftState |= ssRight;
	ApplyShortCut(Key, ShiftState);
}

void XrUIManager::Push(IEditorWnd* ui, bool need_deleted)
{
	m_UIArray.push_back(ui);
	ui->Flags.set(!need_deleted, IEditorWnd::F_NoDelete);
}

void XrUIManager::Remove(IEditorWnd* ui)
{
	auto Iter = std::find(m_UIArray.begin(), m_UIArray.end(), ui);
	if (Iter != m_UIArray.end())
	{
		m_UIArray.erase(Iter);
	}
}

void XrUIManager::PushBegin(IEditorWnd* ui, bool need_deleted)
{
	m_UIArray.insert(m_UIArray.begin(), ui);
	ui->Flags.set(!need_deleted, IEditorWnd::F_NoDelete);
}

void XrUIManager::Draw()
{
	ImGui::NewFrame();
	ImGuizmo::BeginFrame();

	ImGui::PushFont(FontsStorage["_fa"]);
	ImGui::PushFont(FontsStorage[ImCurrentFont]);

	{
		m_MenuBarHeight = 32;
		const float headerSize = m_MenuBarHeight + UIToolBarSize;
		ImGuiViewport* viewport = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x, viewport->Pos.y + headerSize));
		ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, viewport->Size.y - headerSize));
		ImGui::SetNextWindowViewport(viewport->ID);
		ImGuiWindowFlags window_flags = 0
			| ImGuiWindowFlags_NoDocking
			| ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse
			| ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove
			| ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus
			| ImGuiWindowFlags_NoBackground;

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3, 2));
		ImGui::Begin("MyDockspace", NULL, window_flags);
		ImGuiID dockMain = ImGui::GetID("MyDockspace");

		ImGui::DockSpace(dockMain);
		ImGui::End();
		ImGui::PopStyleVar(4);
	}

	bool CopyBool = IsEnableInput;
	if (!CopyBool)
	{
		ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
	}
	
	OnDrawUI();
	
	for (IEditorWnd* ui : m_UIArray)
	{
		ui->BeginDraw();
		ui->Draw();
		ui->EndDraw();
	}

	if (!CopyBool)
	{
		ImGui::PopItemFlag();
	}

	ImGui::PopFont();
	ImGui::PopFont();
}

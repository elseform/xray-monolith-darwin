#include "stdafx.h"
#ifdef __APPLE__
#include "xr_window_platform.h"
#endif
#include "imgui_base.h"
#ifdef __APPLE__
#include "xr_imgui_darwin.h"
#endif
#include <imgui.h>
#include "device.h"
#include "IGame_Persistent.h"
#include "FDemoRecord.h"
#include "imgui_compressed_fonts.h"
#include "XR_IOConsole.h"

static bool xrayOpenInShellFn_Disabled(ImGuiContext*, const char*)
{
    return true;
}

namespace xr_imgui
{
    static bool imgui_demo = false;
    static bool imgui_metrics = false;

    ide::ide()
        : keyboard_code_page(CP_ACP), m_backend_data(nullptr), m_input(false), m_render(nullptr), m_shown(false), firstframe(true)
    {
        ImGui::SetAllocatorFunctions(
            [](size_t size, void* /*user_data*/)
            {
                return xr_malloc(size);
            },
            [](void* ptr, void* /*user_data*/)
            {
                xr_free(ptr);
            }
        );

        m_context = ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable;
        io.BackendPlatformName = "imgui_impl_xray";
        io.BackendFlags |= ImGuiBackendFlags_HasSetMousePos;

        ImGui::GetPlatformIO().Platform_OpenInShellFn = xrayOpenInShellFn_Disabled;
        ImGui::SetColorEditOptions(ImGuiColorEditFlags_Float | ImGuiColorEditFlags_DisplayRGB | ImGuiColorEditFlags_InputRGB | ImGuiColorEditFlags_PickerHueBar);
        Device.seqResolutionChanged.Add(this);
    }

    ide::~ide()
    {
        ImGui::DestroyContext(m_context);
    }

#ifdef __APPLE__
    // The native executable adds a "Darwin" menu and its windows to the editor.
    static void (*g_extension_menu)() = nullptr;
    static void (*g_extension_frame)(bool shown) = nullptr;
#endif

    void ide::OnDeviceCreate()
    {
        m_render = RenderFactory->CreateImGuiRender();
        m_render->OnDeviceCreate(m_context);
    }

    void ide::OnDeviceDestroy()
    {
        m_render->OnDeviceDestroy();
        RenderFactory->DestroyImGuiRender(m_render);
        m_render = nullptr;
    }

    void ide::OnDeviceResetBegin() const
    {
        // seqFrame records the editor before Begin() runs a queued vid_restart.
        // Invalidate releases the font view those lists still name, and the rest
        // of the reset reuses that memory before OnRender.
        if (m_frame_prepared)
            m_gpu_draw_stale = true;
        m_render->OnDeviceResetBegin();
    }

    void ide::OnDeviceResetEnd() const
    {
        m_render->OnDeviceResetEnd();
    }

    void ide::OnAppStart()
    {
        ImGuiIO& io = ImGui::GetIO();

        string_path fName;
        FS.update_path(fName, "$app_data_root$", io.IniFilename);
        // ImGui opens these with plain fopen, which does not understand '\'.
        xr_strcpy(fName, xr_native_path(fName));
        io.IniFilename = xr_strdup(fName);

        FS.update_path(fName, "$logs$", io.LogFilename);
        xr_strcpy(fName, xr_native_path(fName));
        io.LogFilename = xr_strdup(fName);

        string_path configPath;
        FS.update_path(configPath, "$game_textures$", "fonts\\$default.ltx");
        ImFontConfig FontConfig = LoadImGuiFontConfig(configPath, "$default");
        ImFont* defaultFont = xr_imgui_add_embedded_fonts(io, &FontConfig);
        R_ASSERT(defaultFont);
        ImFonts.emplace(mk_pair("$default", defaultFont));

        // load fonts from gamedata/textures/fonts/
        string_path fontPath;
        if (FS.exist(fontPath, "$game_textures$", "fonts\\"))
        {
            FS_FileSet fset;
            FS.file_list(fset, fontPath, FS_ListFiles, "*.ttf,*.otf");

            for (FS_FileSet::iterator it = fset.begin(); it != fset.end(); it++)
            {
                LPCSTR _name = it->name.c_str();
                string_path _fn;
                strconcat(sizeof(_fn), _fn, fontPath, _name);
                *strext(_name) = 0;
                LoadImGuiFont(_fn, _name);
            }
        }

        Device.seqFrame.Add(this, -5);
        Device.seqRender.Add(this, -5);
    }

    void ide::OnAppEnd()
    {
        ImGuiIO& io = ImGui::GetIO();
        xr_free(io.IniFilename);
        xr_free(io.LogFilename);

        Device.seqFrame.Remove(this);
        Device.seqRender.Remove(this);
    }

    void ide::OnScreenResolutionChanged()
    {
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = { static_cast<float>(Device.clientWidth), static_cast<float>(Device.clientHeight) };
    }

    void ide::OnFrame()
    {
        m_gpu_draw_stale = false;
        m_frame_prepared = false;
#ifdef __APPLE__
        // Hidden startup rendering needs the same ImGui preparation as an active
        // frame. Keep the game hidden without rendering an unstarted ImGui frame.
        if (!Device.b_is_Active && !xr_window_startup_frame_token()) return;
#else
        if (!Device.b_is_Active) return;
#endif

        const float frametime = m_timer.GetElapsed_sec();
        m_timer.Start();

        ImGuiIO& io = ImGui::GetIO();
        io.DeltaTime = frametime;

        m_render->Frame();

        if (firstframe)
        {
            OnScreenResolutionChanged();
            ImGui::NewFrame();
        }
        
        m_frame_prepared = true;
        if (is_shown())
        {
            ShowMain();
            if (imgui_demo)     ImGui::ShowDemoWindow(&imgui_demo);
            if (imgui_metrics)  ImGui::ShowMetricsWindow(&imgui_metrics);
        }

        CDemoRecord::ImGuiFrame(is_shown());
#ifdef __APPLE__
        if (g_extension_frame)
            g_extension_frame(is_shown());
#endif

        if (io.WantSetMousePos)
        {
            POINT pos = { (int)io.MousePos.x, (int)io.MousePos.y };
            ClientToScreen(Device.m_hWnd, &pos);
            SetCursorPos(pos.x, pos.y);
        }

        const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_AnyWindow);
        const bool double_click = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        if (double_click && !focused)
        {
            EnableInput(false);
        }
    }

    void ide::OnRender()
    {
        // Activation can change between frame callbacks. Only consume UI state
        // prepared by OnFrame, including the hidden startup frame.
        if (!m_frame_prepared) return;
        m_frame_prepared = false;
        ImGui::Render();
        if (m_gpu_draw_stale)
            m_gpu_draw_stale = false;
        else
            m_render->Render(ImGui::GetDrawData());

        if (firstframe)
        {
            firstframe = false;
            return;
        }

        ImGui::NewFrame();
    }

    void ide::ShowMain()
    {
        if (ImGui::BeginMainMenuBar())
        {
            if (ImGui::BeginMenu("File"))
            {
                if (ImGui::MenuItem("Stats", nullptr, psDeviceFlags.test(rsStatistic)))
                    psDeviceFlags.set(rsStatistic, !psDeviceFlags.test(rsStatistic));

                if (ImGui::MenuItem("Performance"))
                    Console->Execute("gpu_timeline");

                g_pGamePersistent->ImGui_OnRender("MenuFile");

                if (ImGui::MenuItem("Close"))
                    Show(false);

                ImGui::EndMenu();
            }

            g_pGamePersistent->ImGui_OnRender("MenuBar");

#ifdef __APPLE__
            if (g_extension_menu)
                g_extension_menu();
#endif

            if (ImGui::BeginMenu("About"))
            {
                if (ImGui::MenuItem("Demo", nullptr, imgui_demo))
                    imgui_demo = !imgui_demo;

                if (ImGui::MenuItem("Metrics", nullptr, imgui_metrics))
                    imgui_metrics = !imgui_metrics;

                ImGui::EndMenu();
            }

            ImGui::EndMainMenuBar();

            g_pGamePersistent->ImGui_OnRender("Main");
        }

        const ImGuiViewport* Viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(Viewport->WorkPos);
        ImGui::SetNextWindowSize(Viewport->WorkSize);
        ImGui::SetNextWindowViewport(Viewport->ID);
        ImGui::SetNextWindowBgAlpha(0);

        constexpr ImGuiWindowFlags dockspace_window_flags = 0
            | ImGuiWindowFlags_NoTitleBar
            | ImGuiWindowFlags_NoCollapse
            | ImGuiWindowFlags_NoResize
            | ImGuiWindowFlags_NoMove
            | ImGuiWindowFlags_NoDocking
            | ImGuiWindowFlags_NoNavFocus;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        if (ImGui::Begin("DockSpaceViewport_Main", nullptr, dockspace_window_flags))
        {
            ImGui::DockSpace(ImGui::GetID("DockSpace"), ImVec2(0.0f, 0.0f), ImGuiDockNodeFlags_PassthruCentralNode);
        }
        ImGui::End();
        ImGui::PopStyleVar(3);
    }

    void ide::Show(bool bShow)
    {
        if (m_shown == bShow) return;

        m_shown = bShow;
        m_shown ? IR_Capture() : IR_Release();
        g_pGamePersistent->ImGui_OnShow(m_shown);
    }

    ImFont* ide::GetFont(LPCSTR name)
    {
        if (!name || xr_strlen(name) == 0)
            return nullptr;

        char* lowstring = xr_strdup(name);
        auto pair = ImFonts.find(xr_strlwr(lowstring));
        xr_free(lowstring);

        if (pair != ImFonts.end())
            return pair->second;

        return nullptr;
    }

    ImFontConfig ide::LoadImGuiFontConfig(string_path path, LPCSTR name)
    {
        ImFontConfig FontConfig = {};
        xr_strcpy(FontConfig.Name, sizeof(FontConfig.Name), name);
        FontConfig.OversampleH = 2;
        FontConfig.SizePixels = xrImGuiFontSize;

        char* ext = strext(path);
        xr_strcpy(ext, sizeof(ext), ".ltx");

        if (!FS.exist(path)) return FontConfig;

        CInifile* config = CInifile::Create(path);

        FontConfig.OversampleH = READ_IF_EXISTS(config, r_u8, "font", "oversampleh", 2);
        FontConfig.OversampleV = READ_IF_EXISTS(config, r_u8, "font", "oversamplev", 1);
        FontConfig.PixelSnapH = READ_IF_EXISTS(config, r_bool, "font", "pixelsnaph", false);
        FontConfig.GlyphExtraSpacing = *(ImVec2*)&READ_IF_EXISTS(config, r_fvector2, "font", "glyphextraspacing", Fvector2().set(0, 0));
        FontConfig.GlyphOffset = *(ImVec2*)&READ_IF_EXISTS(config, r_fvector2, "font", "glyphoffset", Fvector2().set(0, 0));
        FontConfig.EllipsisChar = READ_IF_EXISTS(config, r_u16, "font", "ellipsischar", 0);
        FontConfig.SizePixels = READ_IF_EXISTS(config, r_float, "font", "sizepixels", xrImGuiFontSize);
        FontConfig.GlyphMinAdvanceX = READ_IF_EXISTS(config, r_float, "font", "glyphminadvancex", 0.f);
        FontConfig.GlyphMaxAdvanceX = READ_IF_EXISTS(config, r_float, "font", "glyphmaxadvancex", FLT_MAX);
        FontConfig.RasterizerMultiply = READ_IF_EXISTS(config, r_float, "font", "rasterizermultiply", 1.f);
        FontConfig.RasterizerDensity = READ_IF_EXISTS(config, r_float, "font", "rasterizerdensity", 1.f);

        CInifile::Destroy(config);
        return FontConfig;
    }

    void ide::LoadImGuiFont(string_path path, LPCSTR name)
    {
        if (!FS.exist(path)) return;

        IReader* FontReader = FS.r_open(path);

        ImFontConfig FontConfig = LoadImGuiFontConfig(path, name);
        FontConfig.FontDataOwnedByAtlas = false;

        ImGuiIO& io = ImGui::GetIO();
        ImFont* FontHandle = io.Fonts->AddFontFromMemoryTTF(FontReader->pointer(), FontReader->length(), FontConfig.SizePixels, &FontConfig, io.Fonts->GetGlyphRangesCyrillic());
        R_ASSERT(FontHandle);

        ImFonts.emplace(mk_pair(name, FontHandle));
        ImGuiFontsPtr.push_back(FontReader);
    }

} // namespace xr_imgui

#ifdef __APPLE__
void xr_imgui_set_extension(void (*menu)(), void (*frame)(bool shown))
{
    xr_imgui::g_extension_menu = menu;
    xr_imgui::g_extension_frame = frame;
}

void xr_imgui_hide_editor()
{
    Device.imgui().Show(false);
}
#endif

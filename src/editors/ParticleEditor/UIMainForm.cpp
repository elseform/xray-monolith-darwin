#include "stdafx.h"

#include "../xrECore/Editor/EditorChooseEvents.h"
#include "imgui_internal.h"
UIMainForm* MainForm = nullptr;
UIMainForm::UIMainForm()
{
#ifdef DEBUG
    xrLogger::EnableFastDebugLog();
#endif
    EnableReceiveCommands();
    if (!ExecCommand(COMMAND_INITIALIZE, (u32)0, (u32)0)) 
    {
        xrLogger::FlushLog();
        exit(-1);
    }
    ExecCommand(COMMAND_UPDATE_GRID);
    ExecCommand(COMMAND_RENDER_FOCUS);
    FillChooseEvents();
    m_TopBar = new UITopBarForm();
    m_Render = new UIRenderForm();
    m_MainMenu = new UIMainMenuForm();
    m_LeftBar = new UILeftBarForm();
    m_RightBar = new UIRightBarForm();
}

UIMainForm::~UIMainForm()
{
    ClearChooseEvents();
    xr_delete(m_RightBar);
    xr_delete(m_LeftBar);
    xr_delete(m_MainMenu);
    xr_delete(m_Render);
    xr_delete(m_TopBar);
    ExecCommand(COMMAND_DESTROY, (u32)0, (u32)0);
}

void UIMainForm::ApplyDefaultLayout()
{
    if (m_LayoutInitialized && !m_ResetLayout)
        return;
    ImGuiWindow* host = ImGui::FindWindowByName("MyDockspace");
    if (!host)
        return;
    const ImGuiID dock = host->GetID("MyDockspace");
    ImGuiDockNode* node = ImGui::DockBuilderGetNode(dock);
    if (!m_ResetLayout && node && node->IsSplitNode())
    {
        m_LayoutInitialized = true;
        return;
    }
    ImGui::DockBuilderRemoveNode(dock);
    ImGui::DockBuilderAddNode(dock, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodePos(dock, host->Pos);
    ImGui::DockBuilderSetNodeSize(dock, host->Size);
    ImGuiID centre = dock;
    const ImGuiID left = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Left, 0.23f, nullptr, &centre);
    const ImGuiID right = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Right, 0.30f, nullptr, &centre);
    const ImGuiID bottom = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Down, 0.24f, nullptr, &centre);
    ImGui::DockBuilderDockWindow("Render##0", centre);
    ImGui::DockBuilderDockWindow("LeftBar", left);
    ImGui::DockBuilderDockWindow("RightBar", right);
    ImGui::DockBuilderDockWindow("Log", bottom);
    ImGui::DockBuilderFinish(dock);
    m_LayoutInitialized = true;
    m_ResetLayout = false;
}

void UIMainForm::Draw()
{
    ApplyDefaultLayout();
    m_MainMenu->Draw();
    m_TopBar->Draw();
    m_RightBar->Draw();
    m_LeftBar->Draw();
    m_Render->Draw();
}

bool UIMainForm::Frame()
{
    if(UI)  return UI->Idle();
    return false;
}

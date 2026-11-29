#include "stdafx.h"
#include "IconsFontAwesome6.h"

#include <spawn.h>
#include <unistd.h>

extern char** environ;

void UITopBarForm::Draw()
{
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x, viewport->Pos.y + UI->GetMenuBarHeight()));
    ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, UIToolBarSize));
    ImGui::SetNextWindowViewport(viewport->ID);

    ImGuiWindowFlags window_flags = 0
        | ImGuiWindowFlags_NoTitleBar
        | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoDocking
        | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoScrollbar
        | ImGuiWindowFlags_NoSavedSettings
        ;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(2, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(2, 2));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2, 2));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.f);
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.f, 0.f, 0.f, 0.f));
    if (ImGui::Begin("TOOLBAR", nullptr, window_flags))
    {
        const ImVec2 buttonSize(UIToolBarSize, UIToolBarSize);
        auto button = [&](const char* label, const char* hint, void (UITopBarForm::*click)())
        {
            if (ImGui::Button(label, buttonSize))
                (this->*click)();
            if (ImGui::IsItemHovered())
            {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                ImGui::SetTooltip("%s", hint);
            }
        };

        button(ICON_FA_ROTATE_LEFT "##Undo", "Undo the last action.", &UITopBarForm::ClickUndo);
        ImGui::SameLine();
        button(ICON_FA_ROTATE_RIGHT "##Redo", "Repeat the last action.", &UITopBarForm::ClickRedo);
        ImGui::SameLine();
        button(ICON_FA_FLOPPY_DISK "##SaveParticles", "Save the particles in unpacked form, in 'rawdata/particles'", &UITopBarForm::ClickSaveParticles);
        ImGui::SameLine();
        button(ICON_FA_ROTATE "##ReloadParticles", "Reload particles from 'rawdata/particles'", &UITopBarForm::ClickReloadParticles);
        ImGui::SameLine();
        button(ICON_FA_FILE_IMPORT "##OpenXR", "Open file .xr", &UITopBarForm::ClickOpen);
        ImGui::SameLine();
        button(ICON_FA_FILE_EXPORT "##SaveXR", "Save file .xr", &UITopBarForm::ClickSaveXr);
        ImGui::SameLine();
        button(ICON_FA_FOLDER_OPEN "##OpenGameData", "Open folder 'GameData'", &UITopBarForm::ClickOpenGameData);
        ImGui::SameLine();
        button(ICON_FA_CHECK "##Validate", "Particle Validation.", &UITopBarForm::ClickValidate);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(7);
}

void UITopBarForm::ClickUndo()
{
    ExecCommand(COMMAND_UNDO);
}

void UITopBarForm::ClickRedo()
{
    ExecCommand(COMMAND_REDO);
}

void UITopBarForm::ClickSaveParticles()
{
    ExecCommand(COMMAND_SAVE);
}
void UITopBarForm::ClickReloadParticles()
{
    ExecCommand(COMMAND_LOAD);
}

void UITopBarForm::ClickOpen()
{
    ExecCommand(COMMAND_LOAD_XR);
}
void UITopBarForm::ClickSaveXr()
{
    ExecCommand(COMMAND_SAVE_XR);
}

void UITopBarForm::ClickOpenGameData()
{
    string_path GameDataPath;
    FS.update_path(GameDataPath, "$game_data$", "");
    xr_native_path native(GameDataPath);
    pid_t pid = 0;
    char* argv[] = {
        const_cast<char*>("/usr/bin/open"),
        const_cast<char*>(native.c_str()),
        nullptr
    };
    posix_spawn(&pid, "/usr/bin/open", nullptr, nullptr, argv, environ);
}

void UITopBarForm::ClickValidate()
{
    ExecCommand(COMMAND_VALIDATE);
}

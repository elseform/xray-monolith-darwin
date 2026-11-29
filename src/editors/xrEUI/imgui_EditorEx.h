#pragma once

inline ImVec2 originalFramePadding{ 0,0 };

inline bool IXBeginMainMenuBar()
{
	float UIMainMenuSize = GUIManager ? GUIManager->GetMenuBarHeight() : 32.0f;
	ImGuiViewport* viewport = ImGui::GetMainViewport();
	ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, UIMainMenuSize));
	ImGuiStyle& style = ImGui::GetStyle();
	originalFramePadding = style.FramePadding;

	style.FramePadding.y = 9.0f;
	if (!ImGui::BeginMainMenuBar())
	{
		return false;
	}
	return true;
}

inline void IXEndMainMenuBar()
{
	ImGui::EndMainMenuBar();
	ImGuiStyle& style = ImGui::GetStyle();
	style.FramePadding = originalFramePadding;
}

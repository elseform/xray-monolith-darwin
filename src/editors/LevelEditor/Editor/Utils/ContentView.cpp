#include "stdafx.h"
#include "ContentView.h"

CContentView* GContentView = nullptr;
CContentView::CContentView()
{
 RootDir = "$game_data$";
 CurrentDir = RootDir;
}
void CContentView::Init() { RescanDirectory(); }
void CContentView::Destroy() { Thumbnail.Clear(); Objects.clear(); Thumbnails.clear(); }
void CContentView::RescanDirectory()
{
 Objects.clear(); Thumbnails.clear();
 FS.file_list(Objects, "$game_data$", FS_ListFiles, "*.object");
 FS.file_list(Thumbnails, "$game_data$", FS_ListFiles, "*.thm");
 Msg("* Level Editor library: %u objects, %u thumbnails in merged game data", unsigned(Objects.size()), unsigned(Thumbnails.size()));
}
void CContentView::Draw()
{
 if (ImGui::Begin("Content Browser"))
 {
  if (ImGui::Button("Refresh")) RescanDirectory();
  ImGui::SameLine(); Filter.Draw("Filter");
  ImGui::TextUnformatted("Game data, archives and selected mods");
  if (ImGui::CollapsingHeader("Objects", ImGuiTreeNodeFlags_DefaultOpen))
  {
   if (Objects.empty()) ImGui::TextUnformatted("No editor .object sources are available in this install.");
   for (const auto& file : Objects)
    if (Filter.PassFilter(file.name.c_str())) ImGui::Selectable(file.name.c_str());
  }
  if (ImGui::CollapsingHeader("Thumbnails"))
   for (const auto& file : Thumbnails)
    if (Filter.PassFilter(file.name.c_str()) && ImGui::Selectable(file.name.c_str()))
    {
     string_path path;
     FS.update_path(path, "$game_data$", file.name.c_str());
     Thumbnail.Load(xr_path(path));
     Thumbnail.Show();
    }
 }
 ImGui::End();
 Thumbnail.Draw();
}

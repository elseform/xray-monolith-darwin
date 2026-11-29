#include "stdafx.h"
#include "UITextureViewer.h"
#include "../../xrEUI/IconsFontAwesome6.h"

CUITextureViewer::CUITextureViewer()
{
	Texture = new CTexture;
	Zoom = 1.0f;
}

CUITextureViewer::~CUITextureViewer()
{
}

void CUITextureViewer::Draw()
{
	if (!bOpen)
	{
		return;
	}

	ImGui::SetNextWindowSizeConstraints(ImVec2(650, 512), ImVec2(FLT_MAX, FLT_MAX));
	ImGui::Begin("Texture Viewer", &bOpen);

	static const ImVec2 buttonSize(22, 22);

	auto DrawButtonLambda = [&](const char* label, u8 bit, ImVec4 color)
	{
		bool active = (ChannelMask & bit) != 0;
		ImVec4 col = active ? color : ImVec4(0.3f, 0.3f, 0.3f, 1.0f);
		ImVec4 textCol = active ? ImVec4(0, 0, 0, 1) : ImVec4(1, 1, 1, 1);

		ImGui::PushStyleColor(ImGuiCol_Button, col);
		ImGui::PushStyleColor(ImGuiCol_Text, textCol);
		if (ImGui::Button(label, buttonSize))
		{
			if (active) ChannelMask &= ~bit;
			else        ChannelMask |= bit;
			UpdateTexture();
		}
		ImGui::PopStyleColor(2);

		ImGui::SameLine(0.0f, 0.0f);
	};

	DrawButtonLambda("R", Channel_R, ImVec4(1, 0, 0, 1));
	DrawButtonLambda("G", Channel_G, ImVec4(0, 1, 0, 1));
	DrawButtonLambda("B", Channel_B, ImVec4(0, 0, 1, 1));
	DrawButtonLambda("A", Channel_A, ImVec4(1, 1, 1, 1));

	ImVec4 col = GrayMode ? ImVec4(0.7f, 0.7f, 0.7f, 1.0f) : ImVec4(0.3f, 0.3f, 0.3f, 1.0f);
	ImGui::SameLine(0.0f, 10.0f);
	ImGui::PushStyleColor(ImGuiCol_Button, col);
	if (ImGui::Button("Gray", {35, 22}))
	{
		GrayMode = !GrayMode;
		UpdateTexture();
	}
	ImGui::PopStyleColor();

	ImGui::SameLine(0.0f, 10.0f);
	ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 1);

	ImGui::SetNextItemWidth(100.0f);
	ImGui::SliderFloat("##Zoom", &Zoom, 0.1f, 5.0f, "%.1f");
	ImGui::SameLine();
	ImGui::Text(ICON_FA_MAGNIFYING_GLASS);
	ImGui::SameLine();
	ImGui::Text(*SrcData.Format);

	ImGui::SameLine();
	ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 2);
	if (!CurrentFileName.empty())
	{
		ImVec2 WindowPos = ImGui::GetWindowPos();
		ImVec2 WindowSize = ImGui::GetWindowSize();
		ImVec2 TextSize = ImGui::CalcTextSize(CurrentFileName.c_str());

		ImGui::SetCursorPosX(WindowSize.x - TextSize.x - 10);
		ImGui::Text(CurrentFileName.c_str());
	}
	ImGui::Separator();

	if (Texture && Texture->pSurface)
	{
		ImVec2 avail = ImGui::GetContentRegionAvail();
		ImVec2 textureSize((float)SrcData.W, (float)SrcData.H);
		
		textureSize.x *= Zoom;
		textureSize.y *= Zoom;
		
		if (textureSize.x > avail.x || textureSize.y > avail.y)
		{
			float scaleX = avail.x / textureSize.x;
			float scaleY = avail.y / textureSize.y;
			float scale = std::min(scaleX, scaleY);
			
			textureSize.x *= scale;
			textureSize.y *= scale;
		}
		
		ImVec2 pos = ImGui::GetCursorScreenPos();
		pos.x += (avail.x - textureSize.x) * 0.5f;
		pos.y += (avail.y - textureSize.y) * 0.5f;
		
		ImGui::SetCursorScreenPos(pos);
		ImGui::Image(EditorImTexture(Texture->pSurface), textureSize);
	}

	ImGui::End();
}

void CUITextureViewer::LoadFromFile(const xr_path& File)
{
	CurrentFileName = File.xfilename();
	SrcData = DXTUtils::GitPixels(File.xstring().c_str());

	if (!SrcData.W || !SrcData.H || SrcData.P.size() < size_t(SrcData.W) * SrcData.H * 4) return;
 D3D11_TEXTURE2D_DESC desc = {};
 desc.Width = SrcData.W; desc.Height = SrcData.H;
 desc.MipLevels = desc.ArraySize = 1;
 desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
 desc.SampleDesc.Count = 1;
 desc.Usage = D3D11_USAGE_DEFAULT;
 desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
 ID3D11Texture2D* texture = nullptr;
 if (FAILED(REDevice->CreateTexture2D(&desc, nullptr, &texture))) return;
 if (!Texture) Texture = new CTexture();
 Texture->surface_set(texture);
 texture->Release();
	UpdateTexture();
}

void CUITextureViewer::UpdateTexture()
{
	if (!Texture)
	{
		return;
	}

	U8Vec output;
 output.resize(size_t(SrcData.W) * SrcData.H * 4);
 uint8_t* dst = output.data();
	bool fullMask = (ChannelMask == (Channel_R | Channel_G | Channel_B | Channel_A));

	for (size_t y = 0; y < SrcData.H; y++)
	{
		uint8_t* row = dst + y * SrcData.W * 4;
		for (size_t x = 0; x < SrcData.W; x++)
		{
			size_t idx = (y * SrcData.W + x) * 4;
			uint8_t r = SrcData.P[idx + 0];
			uint8_t g = SrcData.P[idx + 1];
			uint8_t b = SrcData.P[idx + 2];
			uint8_t a = SrcData.P[idx + 3];

			uint8_t R, G, B, A;

			if (fullMask)
			{
				R = b;
				G = g;
				B = r;
				A = a;
			}

			else if (GrayMode)
			{
				uint8_t v = 0;
				if (ChannelMask & Channel_R) v = b;
				if (ChannelMask & Channel_G) v = g;
				if (ChannelMask & Channel_B) v = r;
				if (ChannelMask & Channel_A) v = a;

				R = G = B = v;
				A = 255;
			}
			else
			{
				R = (ChannelMask & Channel_R) ? b : 0;
				G = (ChannelMask & Channel_G) ? g : 0;
				B = (ChannelMask & Channel_B) ? r : 0;
				A = (ChannelMask & Channel_A) ? a : 255;
			}

			row[x * 4 + 0] = B;
			row[x * 4 + 1] = G;
			row[x * 4 + 2] = R;
			row[x * 4 + 3] = A;
		}
	}

	auto* context = static_cast<ID3D11DeviceContext*>(EDevice->GetRenderContext());
 context->UpdateSubresource(Texture->pSurface, 0, nullptr, output.data(), SrcData.W * 4, 0);
}
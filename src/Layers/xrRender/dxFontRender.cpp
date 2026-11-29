#include "stdafx.h"
#include "dxFontRender.h"

#include "../../xrEngine/GameFont.h"

dxFontRender::dxFontRender()
{
}

dxFontRender::~dxFontRender()
{
	pShader.destroy();
	pGeom.destroy();
}

void dxFontRender::Initialize(LPCSTR cShader, LPCSTR cTexture)
{
	pShader.create(cShader, cTexture);
	pGeom.create(FVF::F_TL, RCache.Vertex.Buffer(), RCache.QuadIB);
}

extern ENGINE_API xr_atomic_bool g_bRendering;
extern ENGINE_API Fvector2 g_current_font_scale;

void dxFontRender::RenderFragment(CGameFont& owner, u32 first, u32 last, u32 length, bool shadow)
{
    u32 offset;
    auto* vertices = static_cast<FVF::TL*>(RCache.Vertex.Lock(length * 4, pGeom.stride(), offset));
    auto* start = vertices;
    for (u32 i = first; i < last; ++i)
    {
        const auto& string = owner.strings[i];
        u32 color = string.c, bottom = color;
        if (shadow)
        {
            if (!font_support::shadow_color(color, color)) continue;
            bottom = color;
        }
        else if (owner.uFlags & CGameFont::fsGradient)
            bottom = color_rgba(color_get_R(color) / 2, color_get_G(color) / 2, color_get_B(color) / 2, color_get_A(color));

        wide_char text[MAX_MB_CHARS] = {};
        const u32 count = owner.DecodeText(text, nullptr, MAX_MB_CHARS, string.string);
        const float width_scale = owner.GetWidthScale(string.height);
        float width = 0.f;
        for (u32 j = 1; j <= count; ++j) width += owner.CharAdvance(text[j]);
        width *= width_scale * owner.vInterval.x;
#if defined(USE_DX11)
        constexpr bool dx11 = true;
#else
        constexpr bool dx11 = false;
#endif
        const auto layout = font_support::layout(string.x, string.y, string.height, owner.GetHeightScale(),
            width, string.align, g_current_font_scale.x, g_current_font_scale.y, shadow, dx11);
        float x = layout.x;
        const float y = layout.y, y2 = layout.bottom;
        for (u32 j = 1; j <= count; ++j)
        {
            const Fvector& glyph = owner.GetCharTC(text[j]);
            const float quad_width = glyph.z * width_scale * g_current_font_scale.x;
            if (!fis_zero(glyph.z))
            {
                float u = glyph.x / owner.vTS.x, v = glyph.y / owner.vTS.y;
                const float texture_width = glyph.z / owner.vTS.x;
#if !defined(USE_DX11)
                u += 0.5f / owner.vTS.x;
                v += 0.5f / owner.vTS.y;
#endif
                vertices++->set(x, y2, bottom, u, v + owner.fTCHeight);
                vertices++->set(x, y, color, u, v);
                vertices++->set(x + quad_width, y2, bottom, u + texture_width, v + owner.fTCHeight);
                vertices++->set(x + quad_width, y, color, u + texture_width, v);
            }
            x += owner.CharAdvance(text[j]) * width_scale * owner.vInterval.x * g_current_font_scale.x;
        }
    }
    const u32 count = static_cast<u32>(vertices - start);
    RCache.Vertex.Unlock(count, pGeom.stride());
    if (count)
    {
        RCache.set_Geometry(pGeom);
        RCache.Render(D3DPT_TRIANGLELIST, offset, 0, count, 0, count / 2);
    }
}

void dxFontRender::OnRender(CGameFont& owner)
{
    VERIFY(g_bRendering);
    if (owner.strings.empty()) return;
    if (pShader) RCache.set_Shader(pShader);
    if (!(owner.uFlags & CGameFont::fsValid))
    {
        CTexture* texture = RCache.get_ActiveTexture(0);
        owner.vTS.set(static_cast<int>(texture->get_Width()), static_cast<int>(texture->get_Height()));
        owner.fTCHeight = owner.fHeight / float(owner.vTS.y);
        owner.uFlags |= CGameFont::fsValid;
    }
    for (u32 first = 0; first < owner.strings.size();)
    {
        u32 last = first + 1;
        u32 length = owner.smart_strlen(owner.strings[first].string);
        while (last < owner.strings.size())
        {
            const u32 next = owner.smart_strlen(owner.strings[last].string);
            if (length + next >= MAX_MB_CHARS) break;
            length += next;
            ++last;
        }
        if (length)
        {
            if (g_fontFlags.test(1u)) RenderFragment(owner, first, last, length, true);
            RenderFragment(owner, first, last, length, false);
        }
        first = last;
    }
}

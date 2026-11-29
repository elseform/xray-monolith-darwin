#pragma once

// Selected once at each post entry. Owns no GPU resources and never reassigns
// renderer targets; shader bindings are submitted explicitly with each draw.
struct PostProcessView
{
    CRenderTarget& target;
    ref_rt& scene;
    ref_rt& color;
    ref_rt& scratch;
    ref_rt& blur_h_2;
    ref_rt& blur_2;
    ref_rt& blur_h_4;
    ref_rt& blur_4;
    ref_rt& blur_h_8;
    ref_rt& blur_8;
    explicit PostProcessView(CRenderTarget& owner) : target(owner),
#if defined(__APPLE__) && RENDER == R_R4
        scene(owner.temporal_post_scene()), color(owner.temporal_post_color()), scratch(owner.temporal_post_scratch()),
        blur_h_2(owner.temporal_post_blur_h_2()), blur_2(owner.temporal_post_blur_2()),
        blur_h_4(owner.temporal_post_blur_h_4()), blur_4(owner.temporal_post_blur_4()),
        blur_h_8(owner.temporal_post_blur_h_8()), blur_8(owner.temporal_post_blur_8())
#else
        scene(owner.rt_Generic_0), color(owner.rt_Color), scratch(owner.rt_dof),
        blur_h_2(owner.rt_blur_h_2), blur_2(owner.rt_blur_2),
        blur_h_4(owner.rt_blur_h_4), blur_4(owner.rt_blur_4),
        blur_h_8(owner.rt_blur_h_8), blur_8(owner.rt_blur_8)
#endif
    {}
    void set_element(ShaderElement* element, u32 pass = 0) const
    {
#if defined(__APPLE__) && RENDER == R_R4
        target.temporal_set_post_element(element, pass);
#else
        RCache.set_Element(element, pass);
#endif
    }
};

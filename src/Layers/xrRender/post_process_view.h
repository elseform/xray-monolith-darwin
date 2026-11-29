#pragma once

// Selected once at each post entry. Owns no GPU resources and never reassigns
// renderer targets; shader bindings are submitted explicitly with each draw.
struct PostProcessView
{
    CRenderTarget& target;
    ref_rt& scene;
    ref_rt& color;
    ref_rt& scratch;
    explicit PostProcessView(CRenderTarget& owner) : target(owner),
#if defined(__APPLE__) && RENDER == R_R4
        scene(owner.temporal_post_scene()), color(owner.temporal_post_color()), scratch(owner.temporal_post_scratch())
#else
        scene(owner.rt_Generic_0), color(owner.rt_Color), scratch(owner.rt_dof)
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

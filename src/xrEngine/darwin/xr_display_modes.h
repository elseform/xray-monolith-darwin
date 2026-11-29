#pragma once
// Native macOS display resolution helpers: 16:9 and 16:10 support within the
// usable (below-notch) pixel grid of a monitor. Pure, allocation-free functions
// so the engine, renderer, AppKit window layer and unit tests share one definition.

#include <algorithm>

struct XrDisplayMode
{
    unsigned w = 0;
    unsigned h = 0;
};

struct XrDisplayModeList
{
    static constexpr unsigned kMaxModes = 32;
    XrDisplayMode modes[kMaxModes] = {};
    unsigned count = 0;
};

// Usable pixel dimensions of a display, excluding the top camera-notch inset.
inline void xr_darwin_usable_size(unsigned raw_w, unsigned raw_h, unsigned safe_top,
                                  unsigned& out_w, unsigned& out_h)
{
    out_w = raw_w;
    out_h = (safe_top > 0 && raw_h > safe_top) ? (raw_h - safe_top) : raw_h;
}

// Largest even-dimensioned size of exact aspect num:den that fits inside w x h.
inline void xr_darwin_fit_aspect(unsigned w, unsigned h, unsigned num, unsigned den,
                                 unsigned& out_w, unsigned& out_h)
{
    if (w == 0 || h == 0 || num == 0 || den == 0)
    {
        out_w = 0;
        out_h = 0;
        return;
    }
    if (w * den > h * num)
    {
        out_h = h;
        out_w = (h * num) / den;
    }
    else
    {
        out_w = w;
        out_h = (w * den) / num;
    }
    out_w &= ~1u;
    out_h &= ~1u;
}

// Fits w x h into the supported [16:10, 16:9] aspect range without growing either axis.
// Displays already in [16:10, 16:9] (including all below-notch MacBooks and 16:9 monitors)
// keep their exact even dimensions; wider screens fit 16:9 and taller screens fit 16:10.
inline void xr_darwin_fit_supported_aspect(unsigned w, unsigned h,
                                           unsigned& out_w, unsigned& out_h)
{
    if (w == 0 || h == 0)
    {
        out_w = 0;
        out_h = 0;
        return;
    }
    if (w * 9u > h * 16u)
    {
        xr_darwin_fit_aspect(w, h, 16u, 9u, out_w, out_h);
    }
    else if (w * 10u < h * 16u)
    {
        xr_darwin_fit_aspect(w, h, 16u, 10u, out_w, out_h);
    }
    else
    {
        out_w = w & ~1u;
        out_h = h & ~1u;
    }
}

// Validates a requested render size against a monitor's usable dimensions and supported
// aspects. Falls back to the monitor's own supported native size if invalid or too large.
inline void xr_darwin_clamp_to_monitor(unsigned req_w, unsigned req_h,
                                       unsigned mon_w, unsigned mon_h,
                                       unsigned& out_w, unsigned& out_h)
{
    unsigned fit_w = 0, fit_h = 0;
    xr_darwin_fit_supported_aspect(req_w, req_h, fit_w, fit_h);
    if (fit_w < 640u || fit_h < 480u || fit_w > mon_w || fit_h > mon_h)
        xr_darwin_fit_supported_aspect(mon_w, mon_h, fit_w, fit_h);
    out_w = fit_w;
    out_h = fit_h;
}

// Builds the deduplicated, ascending list of supported 16:9 and 16:10 render sizes
// that fit inside the monitor's usable dimensions (mon_w x mon_h).
inline XrDisplayModeList xr_darwin_build_vid_modes(unsigned mon_w, unsigned mon_h)
{
    static constexpr XrDisplayMode kStandardModes[] = {
        // 16:9 ladder
        {1280u, 720u},
        {1600u, 900u},
        {1920u, 1080u},
        {2560u, 1440u},
        {3200u, 1800u},
        {3840u, 2160u},
        // 16:10 ladder (standard + MacBook Retina below-notch native sizes)
        {1280u, 800u},
        {1440u, 900u},
        {1680u, 1050u},
        {1920u, 1200u},
        {2560u, 1600u},
        {2880u, 1800u},
        {3024u, 1890u},
        {3456u, 2160u},
    };

    XrDisplayModeList list;
    const auto add = [&list, mon_w, mon_h](unsigned w, unsigned h)
    {
        w &= ~1u;
        h &= ~1u;
        if (w < 640u || h < 480u || w > mon_w || h > mon_h || list.count >= XrDisplayModeList::kMaxModes)
            return;
        for (unsigned i = 0; i < list.count; ++i)
            if (list.modes[i].w == w && list.modes[i].h == h)
                return;
        list.modes[list.count++] = {w, h};
    };

    for (const XrDisplayMode& m : kStandardModes)
        add(m.w, m.h);

    unsigned w16_9 = 0, h16_9 = 0;
    xr_darwin_fit_aspect(mon_w, mon_h, 16u, 9u, w16_9, h16_9);
    add(w16_9, h16_9);

    unsigned w16_10 = 0, h16_10 = 0;
    xr_darwin_fit_aspect(mon_w, mon_h, 16u, 10u, w16_10, h16_10);
    add(w16_10, h16_10);

    unsigned def_w = 0, def_h = 0;
    xr_darwin_fit_supported_aspect(mon_w, mon_h, def_w, def_h);
    add(def_w, def_h);

    if (list.count == 0 && def_w > 0 && def_h > 0)
        list.modes[list.count++] = {def_w, def_h};

    std::sort(list.modes, list.modes + list.count, [](const XrDisplayMode& a, const XrDisplayMode& b)
    {
        return a.w != b.w ? a.w < b.w : a.h < b.h;
    });
    return list;
}

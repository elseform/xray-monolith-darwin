# Upstream

Compiler algorithms and supporting mesh code come from iX-Ray 1.6 STCoP,
`r1.3.6`, commit `612b165c97d5e6a50ac0a6d1384ac8c95a63dda5`.

`xrLC`, `xrLC_Light`, and the per-level parts of `xrAI` are adapted to the
native engine. `xrSE_Factory` uses Monolith's linked server entities. Native
entry points, joined pthread workers, image loading, and DDS output replace
the Windows compiler UI and DLL entry points. Distributed compilation and
all.spawn merging are excluded.

`NvMender2003`, NvTriStrip, FreeMagic, and the progressive mesh converter keep
their original copyright and license notices in the source files. The DDS
adapter also uses the engine's existing bcdec and Squish copies and licenses.

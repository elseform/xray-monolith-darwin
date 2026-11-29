# Darwin editors

`AnomalyEditors.app` is an experimental macOS port of the
[iX-Ray 1.6 STCoP](https://github.com/ixray-team/ixray-1.6-stcop) editor suite
by the [iX-Ray team](https://github.com/ixray-team), based on GSC Game World's
X-Ray SDK. The bundle contains Level Editor, Particle Editor and the `xrLC`
and `xrAI` offline compilers.

**Unsupported development preview.** Missing features, rendering problems,
unreliable loading and crashes make it unsuitable for normal editing.

Basically I started the port before I knew that Anomaly's level source files are
unobtanium and nobody really uses Level editor.

## Development

The editor code lives under `src/editors/` in the engine checkout.
Editors are excluded from distributed game releases. Local editor build automation is maintained separately.

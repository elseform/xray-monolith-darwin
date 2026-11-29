# Native packer & unpacker

`tools/pack-gamedata.py` is a standalone Python X-Ray archive packer and reader.
`tools/unpack-gamedata.py` is a standalone Python X-Ray archive unpacker that prepares a standard SDK workspace and generates `fs.ltx` / `fs_editor.ltx`.
Python 3.10 or newer is required; no third-party packages are needed.

```sh
python3 tools/packer/native/tools/pack-gamedata.py gamedata --ltx tools/packer/build_patch.ltx --mode strong --windows-text --max-volume-mb 1024 --out output/00_modded_exes_gamedata.db0
python3 tools/packer/native/tools/unpack-gamedata.py --game-root <anomaly_root> --out <sdk_root>
```

Output is deterministic; subsequent volumes are numbered `.db1`, `.db2`, etc.
The CLI retains store/fast/strong modes, extension overrides, LTX filters,
Windows text normalization and volume limits. Archive reader/writer and packing
functions remain available by loading the script with `runpy.run_path`.
The reader accepts short file names and directory markers (for example `ai\`)
in existing X-Ray archives, including Call of Chernobyl data.


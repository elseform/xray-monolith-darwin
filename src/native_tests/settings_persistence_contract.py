#!/usr/bin/env python3
"""Compile production settings persistence and run it on a disposable domain."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

here = Path(__file__).resolve().parent
root = here.parent
darwin = root / "xrEngine" / "darwin"
launcher = darwin / "launcher"
with tempfile.TemporaryDirectory(prefix="settings-persistence-") as directory:
    binary = str(Path(directory) / "settings-persistence")
    compile = [
        "/usr/bin/c++", "-std=c++17", "-fobjc-arc", "-framework", "Cocoa",
        "-I", str(root / "xrCore"), "-I", str(root / "xrEngine"), "-I", str(darwin), "-I", str(launcher),
        str(here / "settings_persistence_contract.mm"),
        str(launcher / "xr_settings_store.mm"),
        str(launcher / "xr_settings_snapshot.mm"),
        str(launcher / "xr_runtime_configuration.mm"),
        str(launcher / "xr_installation_service.mm"),
        str(launcher / "xr_engine_data.mm"),
        str(launcher / "mo2_profile_document.cpp"),
        str(root / "xrCore/darwin" / "mo2_import.cpp"),
        "-larchive", "-lxml2",
        "-o", binary,
    ]
    result = subprocess.run(compile, capture_output=True, text=True)
    if result.returncode:
        print(result.stderr, file=sys.stderr)
        sys.exit(result.returncode)
    env = os.environ.copy()
    env["DARWIN_PREFERENCE_DOMAIN"] = f"com.elseform.AnomalyDXMT.SettingsPersistence.{os.getpid()}"
    for key in ("MTL_HUD_ENABLED", "MTL_CAPTURE_ENABLED", "MTL_DEBUG_LAYER", "MTL_SHADER_VALIDATION",
                "DARWIN_LAUNCHER_METAL_PREFERENCES", "DARWIN_RELAUNCH_RECORD", "DXMT_TEXTURE_UPLOAD"):
        env.pop(key, None)
    try:
        result = subprocess.run([binary], env=env, capture_output=True, text=True)
        print(result.stdout, end="")
        if result.returncode:
            print(result.stderr, file=sys.stderr)
        sys.exit(result.returncode)
    finally:
        # The parent also cleans up when the native runner fails or crashes.
        cleanup = subprocess.run(
            ["/usr/bin/defaults", "delete", env["DARWIN_PREFERENCE_DOMAIN"]],
            capture_output=True, text=True,
        )
        if cleanup.returncode and "not found" not in cleanup.stderr:
            raise RuntimeError(f"preference domain cleanup failed: {cleanup.stderr.strip()}")

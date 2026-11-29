#!/usr/bin/env python3
"""Build a signed Apple Silicon Anomaly.app; see README.md for prerequisites."""
import argparse
from datetime import datetime, timezone
import fcntl
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
from contextlib import ExitStack

root = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--deps-root', type=Path, default=root.parent / 'builds/deps')
parser.add_argument('--dxmt-root', type=Path, default=root.parent / 'dxmt-darwin')
parser.add_argument('--vkd3d-root', type=Path, default=root.parent / 'vkd3d-darwin')
parser.add_argument('--output-dir', type=Path, default=root.parent / 'builds/Anomaly.app',
                    help='New .app destination; existing apps are never replaced')
args = parser.parse_args()
deps, dxmt, vkd3d, app = (p.expanduser().resolve() for p in
                         (args.deps_root, args.dxmt_root, args.vkd3d_root, args.output_dir))
build = root / 'build-release'
env = os.environ | {'MACOSX_DEPLOYMENT_TARGET': '26.0'}
env.setdefault('DXMT_LLVM_PREFIX', str(deps / 'llvm/15.0.7-macos26'))

with ExitStack() as stack:
    handles = []
    for resource in (build, dxmt / 'build/native', deps / 'onetbb/work-2023.2.0-macos26', app.parent):
        lock = resource.parent / f'.{resource.name}.build.lock'
        lock.parent.mkdir(parents=True, exist_ok=True)
        handle = stack.enter_context(lock.open('a+'))
        try:
            fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            handle.seek(0)
            sys.exit(f'Build already running: {lock}\n{handle.read()}')
        handle.seek(0)
        handle.truncate()
        json.dump({'pid': os.getpid(), 'command': sys.argv, 'resource': str(resource)}, handle)
        handle.flush()
        handles.append(handle.fileno())

    def run(*command):
        subprocess.run([str(s) for s in command], cwd=root, env=env,
                       pass_fds=tuple(handles), check=True)

    if app.exists():
        sys.exit(f'Refusing to replace an existing app: {app}')
    run('/bin/zsh', root / 'src/xrCore/darwin/build_tbb.sh',
        deps / 'onetbb/2023.2.0-macos26', deps / 'onetbb/work-2023.2.0-macos26')
    run(sys.executable, dxmt / 'build.py')
    run('cmake', '-S', root, '-B', build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
        '-DBUILD_TESTING=ON', '-DXRAY_BUILD_EDITORS=OFF',
        f'-DXRAY_DXMT_ROOT:PATH={dxmt}', f'-DXRAY_DXMT_NATIVE_BUILD_DIR:PATH={dxmt / "build/native"}',
        f'-DXRAY_VKD3D_ROOT:PATH={vkd3d}', f'-DXRAY_OPENAL_SOFT_PREFIX:PATH={deps / "openal-soft/1.25.2-macos26"}',
        f'-DXRAY_TBB_PREFIX:PATH={deps / "onetbb/2023.2.0-macos26"}',
        f'-DXRAY_WIDL:FILEPATH={os.environ.get("XRAY_WIDL") or shutil.which("widl") or shutil.which("x86_64-w64-mingw32-widl") or ""}',
        f'-DXRAY_DXC_INCLUDE_DIR:PATH={deps / "dxcompiler/1.9.2609-macos-arm64/include"}',
        f'-DXRAY_DXIL_REFLECTION_INCLUDE_DIR:PATH={deps / "dxcompiler/1.9.2609-macos-arm64/DirectX-Headers/include/directx"}',
        f'-DXRAY_METAL_CONVERTER_INCLUDE_DIR:PATH={deps / "metal-shaderconverter/4.0.3-macos/include"}')
    run('cmake', '--build', build, '--target', 'Anomaly.DXMT')
    bundle = root / 'src/xrEngine/darwin/bundle'
    metadata = ['--meta', f'built_at={datetime.now(timezone.utc).strftime("%Y-%m-%d_%H-%M-%S")}']
    for name, repo in (('dxmt', dxmt), ('vkd3d', vkd3d)):
        commit = subprocess.check_output(['git', '-C', str(repo), 'rev-parse', 'HEAD'], text=True).strip()
        metadata += ['--meta', f'{name}_commit={commit}']
    run(sys.executable, bundle / 'package_app.py', '--exe', build / 'src/xrEngine/Anomaly.DXMT',
        '--dxmt-stage', dxmt / 'build/native', '--plist', bundle / 'Info.plist.in',
        '--alsoft-conf', root / 'src/xrSound/alsoft_darwin.conf', '--splash', root / 'src/splash.png',
        '--icon', root / 'src/Anomaly.icon', '--sevenzip', deps / 'sevenzip/26.06-macos26/7zz',
        '--msc-shader-tools', deps / 'dxcompiler/1.9.2609-macos-arm64/libdxcompiler.dylib',
        deps / 'metal-shaderconverter/4.0.3-macos/libmetalirconverter.dylib',
        '--out', app, '--strict-minos', '--strip', *metadata)
    run('codesign', '--verify', '--deep', '--strict', app)
    print(f'Built {app}')

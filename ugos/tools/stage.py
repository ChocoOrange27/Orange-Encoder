"""Build an offline Linux/amd64 Orange Encoder project tree for official ugcli."""
# SPDX-License-Identifier: GPL-3.0-only
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import urllib.request

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / 'ugos'
TOOLS = ROOT / '.tools/ugos'
WORK = ROOT / '.work/ugos'
ENGINE_ROOT = 'ffmpeg-n8.1.4-54-gc9f829d653-linux64-gpl-8.1'
ENGINE = ('ffmpeg-n8.1.4-54.tar.xz',
          'https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/'
          f'autobuild-2026-12-28-13-27/{ENGINE_ROOT}.tar.xz',
          '36c52e9476011fc7488035ac39f7586d8214e2a33df3d25737075cad9927f339')
SDK = ('core.tgz', 'https://registry.npmjs.org/@ugreen-nas/core/-/core-1.8.2.tgz',
       'eb994745b4725cc4d2ab0240e96ce1dc475340a7f164443efaa6ca7c5608311f')


def verified(asset, download):
    name, url, digest = asset
    target = TOOLS / name
    if download and not target.exists():
        temp = target.with_suffix('.partial')
        with urllib.request.urlopen(url, timeout=120) as link, temp.open('wb') as f:
            shutil.copyfileobj(link, f)
        if hashlib.sha256(temp.read_bytes()).hexdigest() != digest:
            raise ValueError(f'Invalid SHA-256 for {url}')
        temp.replace(target)
    if not target.exists() or hashlib.sha256(target.read_bytes()).hexdigest() != digest:
        raise ValueError(f'Missing or invalid {target}. Expected SHA256 {digest} from {url}')
    return target


def extract_engine(archive, destination, common):
    # Copy only these three regular files, preserving the upstream license.
    remaining = {
        f'{ENGINE_ROOT}/bin/ffmpeg': destination / 'ffmpeg',
        f'{ENGINE_ROOT}/bin/ffprobe': destination / 'ffprobe',
        f'{ENGINE_ROOT}/LICENSE.txt': common / 'licenses/ffmpeg/LICENSE.txt',
    }
    with tarfile.open(archive, 'r|xz') as files:
        for f in files:
            if f.isfile() and f.name in remaining:
                out = remaining.pop(f.name)
                out.parent.mkdir(parents=True, exist_ok=True)
                with files.extractfile(f) as stream, out.open('xb') as target:
                    shutil.copyfileobj(stream, target)
                out.chmod(0o755 if out.parent == destination else 0o644)
                if not remaining:
                    break
    if remaining:
        raise ValueError(f'Missing {sorted(remaining)}')


def copy_ui(archive, www, version):
    # Version the complete module graph. UGOS caches JS and CSS. Use .js for
    # all modules, including on older web servers with no .mjs MIME type.
    assets = www / ('v' + version)
    assets.mkdir(parents=True)
    for f in (SOURCE / 'web').iterdir():
        if f.suffix in ('.js', '.css', '.png'):
            shutil.copyfile(f, assets / f.name)
    html = (SOURCE / 'web/index.html').read_text(encoding='utf-8')
    for attr in ['href', 'src']:
        html = html.replace(f'{attr}="./', f'{attr}="./{assets.name}/')
    (www / 'index.html').write_text(html, encoding='utf-8', newline='\n')
    with tarfile.open(archive) as files:
        for f in files:
            if not re.fullmatch(r'package/dist/(?:chunk-[\w-]+|(?:ugos-core|cloudWindow)/index)\.mjs', f.name):
                continue
            js = files.extractfile(f).read().decode()
            js = js.replace('.mjs"', '.js"').replace("process.env.NODE_ENV", '"production"')
            out = assets / 'sdk' / Path(f.name.removeprefix('package/dist/')).with_suffix('.js')
            out.parent.mkdir(parents=True, exist_ok=True)
            out.write_text(js, encoding='utf-8', newline='\n')
    for f in assets.rglob('*.js'):
        for imported in re.findall(r"""from\s*['"]([^'"]+\.m?js)['"]""", f.read_text(encoding='utf-8')):
            if not (f.parent / imported).is_file():
                raise ValueError(f'Missing module {imported} referenced by {f}')


def stage(args):
    go = TOOLS / 'compat/go/bin/go.exe'
    if os.name != 'nt' or not go.is_file():
        go = 'go'
    env = dict(os.environ, GOOS='linux', GOARCH='amd64', CGO_ENABLED='0',
               GOTOOLCHAIN='local', GOCACHE=str(WORK / 'cache126'), GOPATH=str(WORK / 'gopath'))
    runtime = subprocess.check_output([go, 'env', 'GOVERSION'], cwd=SOURCE, env=env, text=True).strip()
    # Go 1.27 aborts before main when UGOS supplies GODEBUG=tlskyber=0.
    if not re.fullmatch(r'go1\.26\.\d+', runtime):
        raise ValueError(f'UGOS requires a compatible Go 1.26.x build (tested 1.26.12), found {runtime}')
    TOOLS.mkdir(parents=True, exist_ok=True)
    media, sdk = [verified(a, args.download) for a in (ENGINE, SDK)]
    config = (SOURCE / 'project.yaml').read_text(encoding='utf-8')
    v = re.search(r'^version: ([0-9.]+)$', config, re.M)[1]
    version = f'{v}.{args.build:04d}'
    if args.render:
        if config.count('depend_fw_version: "1.18.0.0000"') != 1:
            raise ValueError('Unexpected base firmware requirement, verify render build settings')
        config = config.replace('depend_fw_version: "1.18.0.0000"',
                                'depend_fw_version: "1.20.0.0000"\npermissions: [SYSTEM.ADD_GROUP_RENDER]')
    stage = args.output.resolve()
    stage.mkdir(parents=True, exist_ok=False)
    bin_dir = stage / 'rootfs_amd64/bin'
    common = stage / 'rootfs_common'
    bin_dir.mkdir(parents=True)
    common.mkdir()
    (stage / 'project.yaml').write_text(config, encoding='utf-8', newline='\n')
    subprocess.run([go, 'build', '-trimpath', '-buildvcs=false', '-ldflags',
                    f'-s -w -X main.version={version}', '-o', bin_dir / 'orange-encoder', '.'],
                   cwd=SOURCE, env=env, check=True)
    extract_engine(media, bin_dir, common)
    for f in bin_dir.iterdir():
        with f.open('rb') as stream:
            header = stream.read(20)
        if header[:6] != b'\x7fELF\x02\x01' or header[18:20] != b'\x3e\x00':
            raise ValueError(f'{f.name} is not an amd64 Linux binary')
    copy_ui(sdk, common / 'www', version)
    shutil.copyfile(SOURCE / 'web/icon.png', common / 'icon.png')
    shutil.copyfile(ROOT / 'LICENSE', common / 'LICENSE')
    shutil.copyfile(SOURCE / 'NOTICES.md', common / 'NOTICES.md')
    shutil.copyfile(Path(subprocess.check_output([go, 'env', 'GOROOT'], cwd=SOURCE,
                                                 env=env, text=True).strip()) / 'LICENSE', common / 'LICENSE-Go')
    print(f'{stage} | {version} | {runtime} | render={args.render}')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('output', type=Path, help='New staging directory')
    p.add_argument('--build', type=int, required=True)
    p.add_argument('--render', action='store_true', help='Require firmware 1.20 and request render access')
    p.add_argument('--download', action='store_true', help='Fetch missing upstream archives')
    args = p.parse_args()
    if not 1 <= args.build <= 9999:
        p.error('build must be 1..9999')
    stage(args)

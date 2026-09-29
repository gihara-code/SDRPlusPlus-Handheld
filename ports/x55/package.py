#!/usr/bin/env python3
"""Stage the ARM64 port and create local binary/source archives.

SDRPP_PORT picks the device (x55 by default, r36s); every port packages the
same binary. SDRPP_BUILD is where compile.sh left it (default /out).
"""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import zipfile

SRC = Path('/src')
OUT = Path('/out')
DEVICE = os.environ.get('SDRPP_PORT', 'x55')
PORT_SRC = SRC / 'ports' / DEVICE
PORT_VERSION = {'x55': '0.8', 'r36s': '0.8'}[DEVICE]
CMAKE = Path(os.environ.get('SDRPP_BUILD', '/out')) / 'cmake'
STAGE = OUT / 'package'
PORT = STAGE / ('sdrpp-' + DEVICE)
LIBS = PORT / 'libs.aarch64'
MODULES = {
    'rtl_sdr_source': 'source_modules',
    'radio': 'decoder_modules',
    'audio_sink': 'sink_modules',
    'frequency_manager': 'misc_modules',
}
# These libraries come from ROCKNIX or the selected Westonpack graphics stack.
EXTERNAL = re.compile(
    r'^(ld-linux-aarch64|linux-vdso|libc|libm|libdl|libpthread|librt|'
    r'libresolv|libutil|libstdc\+\+|libgcc_s|libasound)\.so'
    r'|^lib(GL|GLX|GLdispatch|OpenGL|EGL|GLESv1_CM|GLESv2|glapi|gbm|drm)\.so'
    r'|^lib(X11|X11-xcb|Xext|Xrandr|Xinerama|Xcursor|Xi|Xxf86vm|Xrender|'
    r'Xfixes|Xau|Xdmcp|xcb.*|xshmfence)\.so'
    r'|^libwayland-.*\.so|^libSDL2.*\.so'
)


def command(*args):
    return subprocess.check_output(args, text=True, stderr=subprocess.STDOUT)


def stage():
    if STAGE.exists():
        shutil.rmtree(STAGE)
    for directory in (LIBS, PORT / 'modules', PORT / 'licenses'):
        directory.mkdir(parents=True, exist_ok=True)
    shutil.copy2(CMAKE / 'sdrpp', PORT / 'sdrpp.aarch64')
    shutil.copy2(CMAKE / 'core/libsdrpp_core.so', LIBS)
    for module, folder in MODULES.items():
        shutil.copy2(CMAKE / folder / module / (module + '.so'), PORT / 'modules')
    shutil.copytree(SRC / 'root/res', PORT / 'res', ignore=shutil.ignore_patterns('*:Zone.Identifier'))
    for name in ('sdrpp.gptk', 'sdrpp-fallback.gptk', 'run-app.sh', 'README.md'):
        shutil.copy2(PORT_SRC / name, PORT / name)
    shutil.copy2(PORT_SRC / 'config.json', PORT / 'config.default.json')
    # Optional first-run RTL-SDR settings (the R3xS lowers the sample rate).
    if (PORT_SRC / 'rtl_sdr_config.json').exists():
        shutil.copy2(PORT_SRC / 'rtl_sdr_config.json', PORT / 'rtl_sdr_config.default.json')
    launchers = sorted(PORT_SRC.glob('SDR++ *.sh'))
    if len(launchers) != 1:
        raise RuntimeError('Expected one launcher in {}: {}'.format(PORT_SRC, launchers))
    shutil.copy2(launchers[0], STAGE)
    shutil.copy2(PORT_SRC / 'port.json', PORT / ('sdrpp-' + DEVICE + '.port.json'))
    shutil.copy2(SRC / 'license', PORT / 'licenses/LICENSE.sdrpp.txt')
    shutil.copy2(SRC / 'core/libcorrect/LICENSE', PORT / 'licenses/LICENSE.libcorrect.txt')

    # The build tree's RUNPATH names /out/cmake, which is elsewhere when
    # another port packages it (SDRPP_BUILD): resolve the core from LIBS.
    os.environ['LD_LIBRARY_PATH'] = str(LIBS)
    queue = [PORT / 'sdrpp.aarch64', LIBS / 'libsdrpp_core.so'] + sorted((PORT / 'modules').glob('*.so'))
    seen = set()
    externals = set()
    while queue:
        obj = queue.pop(0)
        output = command('ldd', str(obj))
        if 'not found' in output:
            raise RuntimeError('Unresolved dependency of {}:\n{}'.format(obj, output))
        for soname, path in re.findall(r'^\s*(\S+) => (/\S+) ', output, re.M):
            if EXTERNAL.match(soname):
                externals.add(soname)
                continue
            if soname in seen:
                continue
            seen.add(soname)
            target = LIBS / soname
            if not target.exists():
                shutil.copy2(path, target)
            queue.append(target)
            if soname == 'libsdrpp_core.so':
                continue
            license_path = PORT / 'licenses' / ('LICENSE.' + soname.split('.so')[0] + '.txt')
            if soname.startswith('librtlsdr'):
                shutil.copy2('/usr/local/share/port-licenses/LICENSE.librtlsdr.txt', license_path)
                continue
            if soname.startswith('librtaudio'):
                shutil.copy2('/usr/local/share/port-licenses/LICENSE.librtaudio.txt', license_path)
                continue
            # dpkg may index the /lib path or its canonical /usr/lib equivalent.
            for candidate in (path, os.path.realpath(path)):
                try:
                    package = command('dpkg-query', '-S', candidate).split(': ', 1)[0].split(':')[0]
                    shutil.copy2('/usr/share/doc/' + package + '/copyright', license_path)
                    break
                except (subprocess.CalledProcessError, FileNotFoundError):
                    pass
            else:
                raise RuntimeError('Missing license for ' + soname)

    subprocess.check_call(['patchelf', '--set-rpath', '$ORIGIN/libs.aarch64', str(PORT / 'sdrpp.aarch64')])
    for obj in LIBS.iterdir():
        subprocess.check_call(['patchelf', '--set-rpath', '$ORIGIN', str(obj)])
    for obj in (PORT / 'modules').glob('*.so'):
        subprocess.check_call(['patchelf', '--set-rpath', '$ORIGIN/../libs.aarch64', str(obj)])

    elf_files = [PORT / 'sdrpp.aarch64'] + sorted(LIBS.iterdir()) + sorted((PORT / 'modules').glob('*.so'))
    versions = set()
    audit = []
    for obj in elf_files:
        data = obj.read_bytes()
        if data[:6] != b'\x7fELF\x02\x01' or int.from_bytes(data[18:20], 'little') != 183:
            raise RuntimeError('Not an ARM64 ELF: ' + str(obj))
        dynamic = command('readelf', '-d', str(obj))
        if re.search(r'NEEDED.*\[lib(OpenGL|GLX|GLdispatch)\.so', dynamic):
            raise RuntimeError('GLVND dependency in ' + str(obj))
        resolved = command('ldd', str(obj))
        if 'not found' in resolved:
            raise RuntimeError(resolved)
        versions.update(re.findall(r'Name: (GLIBC_[0-9.]+)', command('readelf', '--version-info', str(obj))))
        audit.append(str(obj.relative_to(STAGE)) + '\n' + dynamic + '\n' + resolved)
    (OUT / 'dependencies.txt').write_text('\n'.join(audit))
    max_glibc = max(versions, key=lambda v: tuple(map(int, v[6:].split('.'))))
    info = {
        'port_version': PORT_VERSION,
        'device': DEVICE,
        'upstream_commit': '052167962dbf9adc2a02825f2f428e7613255d50',
        'builder_image': os.environ.get('SDRPP_IMAGE_ID', 'unknown'),
        'compiler': command('g++', '--version').splitlines()[0],
        'modules': sorted(MODULES),
        'minimum_glibc_symbols': max_glibc,
        'external_libraries': sorted(externals),
        'device_tested': False,
        'dependencies': {p: command('pkg-config', '--modversion', p).strip() for p in
                         ('fftw3f', 'volk', 'glfw3', 'libzstd', 'librtlsdr', 'libusb-1.0', 'rtaudio')},
    }
    (PORT / 'build-info.json').write_text(json.dumps(info, indent=2) + '\n')
    (PORT / 'run-app.sh').chmod(0o755)
    (PORT / 'sdrpp.aarch64').chmod(0o755)
    (STAGE / launchers[0].name).chmod(0o644)
    print('Staged {} ELF files; minimum symbols: {}'.format(len(elf_files), max_glibc))


def archive():
    # The zip is emitted only after smoke.sh succeeds.
    result = json.loads((OUT / 'smoke-result.json').read_text())
    if result.get('status') != 'passed':
        raise RuntimeError('Smoke test did not pass')
    shutil.copy2(OUT / 'smoke-result.json', PORT)
    dist = OUT / 'dist'
    dist.mkdir(exist_ok=True)
    binary = dist / ('sdrpp-' + DEVICE + '.zip')
    with zipfile.ZipFile(binary, 'w', zipfile.ZIP_DEFLATED) as z:
        for path in sorted(STAGE.rglob('*')):
            if path.is_file():
                z.write(path, path.relative_to(STAGE))
    source = dist / ('sdrpp-' + DEVICE + '-source.tar.gz')
    def source_filter(member):
        parts = Path(member.name).parts
        # Build trees and earlier releases (backups/) are not source.
        if any(p in ('.git', '.agents', '.codex', 'backups', '__pycache__') or p.startswith('build-') for p in parts):
            return None
        if member.name.endswith(':Zone.Identifier'):
            return None
        return member
    with tarfile.open(source, 'w:gz') as tar:
        tar.add(SRC, arcname='SDRPlusPlus-x55', filter=source_filter)
    hashes = []
    for path in (binary, source):
        hashes.append(hashlib.sha256(path.read_bytes()).hexdigest() + '  ' + path.name)
        print('{}: {} bytes'.format(path, path.stat().st_size))
    (dist / 'SHA256SUMS').write_text('\n'.join(hashes) + '\n')


if __name__ == '__main__':
    {'stage': stage, 'archive': archive}[sys.argv[1]]()

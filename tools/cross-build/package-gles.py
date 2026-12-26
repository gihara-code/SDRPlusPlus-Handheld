#!/usr/bin/env python3
"""Empacota o X55 a partir do cross-compile (equivalente a ports/r36s/package.py stage+archive, sem Docker/ldd)."""
import sys
DEV = sys.argv[1]
CFG = {'x55':('X55','Powkiddy X55, RK3566 Cortex-A55, 1280x720','ports/x55','SDR++ X55 Wayland.sh'),
       'airx':('Air X','Mangmi Air X, SD662 Cortex-A73','ports/x55','SDR++ Air X Wayland.sh'),
       'r36s':('R36S','R36S, RK3326 Cortex-A35, 640x480','ports/r36s','SDR++ R36S Wayland.sh'),
       'rg35xxh':('RG35XX H','Anbernic RG35XX H, H700 Cortex-A53, 640x480','ports/r36s','SDR++ RG35XX H Wayland.sh')}[DEV]
LABEL, CPU, PORTDIR, LAUNCHER = CFG
import hashlib, json, re, shutil, subprocess, zipfile
from pathlib import Path
HERE = Path(__file__).resolve().parent
BUILD = HERE.parents[1].parent/'SDRPlusPlus-Handheld-build'
SRC = HERE.parents[1]; PS = SRC/PORTDIR
W = Path('/opt/x55/work/sdrpp-%s-gles'%DEV+''); SR = Path('/opt/x55/sdrpp-sysroot')
OUT = (BUILD/('dist-gles-'+DEV)); STAGE = OUT/'package'
PORT = STAGE/('sdrpp-'+DEV); LIBS = PORT/'libs.aarch64'
MODS = {'rtl_sdr_source':'source_modules','radio':'decoder_modules','audio_sink':'sink_modules','frequency_manager':'misc_modules'}
EXT = re.compile(r'^(ld-linux-aarch64|libc|libm|libdl|libpthread|librt|libresolv|libutil|libstdc\+\+|libgcc_s|libasound)\.so'
  r'|^lib(GL|GLX|GLdispatch|OpenGL|EGL|GLESv1_CM|GLESv2|glapi|gbm|drm)\.so'
  r'|^lib(X11|X11-xcb|Xext|Xrandr|Xinerama|Xcursor|Xi|Xxf86vm|Xrender|Xfixes|Xau|Xdmcp|xcb.*|xshmfence)\.so|^libwayland-.*\.so|^libSDL2.*\.so')
def sh(*a): return subprocess.check_output(a, text=True)
def git_args():
    # Um worktree criado no Windows aponta o .git para um caminho com letra de unidade, que o WSL nao resolve.
    dot = SRC/'.git'
    m = re.match(r'gitdir: ([A-Za-z]):/(.*)', dot.read_text().strip()) if dot.is_file() else None
    if m and sys.platform != 'win32':
        return ['git','-c','safe.directory=*','--git-dir=/mnt/%s/%s'%(m.group(1).lower(), m.group(2)),'--work-tree=%s'%SRC]
    return ['git','-c','safe.directory=*','-C',str(SRC)]
def needed(p): return re.findall(r'NEEDED.*\[(.+?)\]', sh('readelf','-d',str(p)))
def find(so):
    if so=='libglfw.so.3': return Path('/opt/x55/glfw34-out/usr/lib/libglfw.so.3.4')
    for d in ('usr/local/lib','usr/lib/aarch64-linux-gnu','lib/aarch64-linux-gnu'):
        c = SR/d/so
        if c.exists(): return c.resolve()
if OUT.exists(): shutil.rmtree(OUT)
for d in (LIBS, PORT/'modules', PORT/'licenses'): d.mkdir(parents=True)
shutil.copy2(W/'sdrpp', PORT/'sdrpp.aarch64'); shutil.copy2(W/'core/libsdrpp_core.so', LIBS)
for m,f in MODS.items(): shutil.copy2(W/f/m/(m+'.so'), PORT/'modules')
shutil.copytree(SRC/'root/res', PORT/'res', ignore=shutil.ignore_patterns('*:Zone.Identifier'))
for n in ('sdrpp.gptk','sdrpp-fallback.gptk','run-app.sh','README.md'): shutil.copy2(PS/n, PORT/n)
shutil.copy2(PS/'config.json', PORT/'config.default.json')
if (PS/'rtl_sdr_config.json').exists(): shutil.copy2(PS/'rtl_sdr_config.json', PORT/'rtl_sdr_config.default.json')
_t = open(HERE/'launcher-gles.sh.in', newline='').read().replace('\r\n','\n')
(STAGE/LAUNCHER).write_text(_t.replace('__LABEL__', LABEL).replace('__CPU__', CPU).replace('__DIR__', 'sdrpp-'+DEV), newline='\n')
(STAGE/LAUNCHER).chmod(0o755)
shutil.copy2(SRC/'license', PORT/'licenses/LICENSE.sdrpp.txt'); shutil.copy2(SRC/'core/libcorrect/LICENSE', PORT/'licenses/LICENSE.libcorrect.txt')
queue = [PORT/'sdrpp.aarch64', LIBS/'libsdrpp_core.so'] + sorted((PORT/'modules').glob('*.so'))
seen, ext = set(), set()
while queue:
    o = queue.pop(0)
    for so in needed(o):
        if so == 'libsdrpp_core.so' or so in seen: continue
        if EXT.match(so): ext.add(so); continue
        seen.add(so); src = find(so)
        if not src: raise SystemExit('missing '+so)
        shutil.copy2(src, LIBS/so); queue.append(LIBS/so)
        base = so.split('.so')[0]
        lic = None
        for p in (SR/'usr/share/doc'/base.replace('lib','lib',1)/'copyright',):
            pass
        pk = {'libglfw':None,'librtlsdr':'rtl-sdr','librtaudio':'rtaudio'}.get(base, 'x')
        cands = [SR/'usr/share/doc'/n/'copyright' for n in (base, base+'3', base+'-1.0-0', 'libusb-1.0-0', 'libvolk1.4', 'libfftw3-single3', 'libzstd1', 'libglu1-mesa')]
        for c in cands:
            if c.exists() and base.replace('-1.0','') [:6] in str(c).replace('-1.0',''):
                shutil.copy2(c, PORT/'licenses'/('LICENSE.'+base+'.txt')); break
# Codecs de audio: o nome do pacote Debian nao segue o do .so; sem a licenca o pacote nao sai.
for base,pkg in (('libmp3lame','libmp3lame0'),('libFLAC','libflac8'),('libogg','libogg0')):
    if any(so.startswith(base+'.so') for so in seen):
        shutil.copy2(SR/'usr/share/doc'/pkg/'copyright', PORT/'licenses'/('LICENSE.'+base+'.txt'))
# O copyright do LAME so aponta para o texto da LGPL, que precisa acompanhar o binario.
if any(so.startswith('libmp3lame.so') for so in seen):
    shutil.copy2('/usr/share/common-licenses/LGPL-2', PORT/'licenses/LGPL-2.txt')
shutil.copy2(BUILD/'work-licenses/LICENSE.librtlsdr.txt', PORT/'licenses/LICENSE.librtlsdr.txt') if (BUILD/'work-licenses').exists() else None
for n,p in (('rtlsdr','/opt/x55/work/rtl-sdr/COPYING'),('rtaudio','/opt/x55/work/rtaudio/LICENSE'),('glfw','/opt/x55/work/glfw/LICENSE.md'),('volk','/opt/x55/work/volk/COPYING')):
    shutil.copy2(p, PORT/'licenses'/('LICENSE.lib'+n+'.txt'))
for f in list(STAGE.rglob('*.sh'))+list(PORT.glob('*.gptk'))+list(PORT.glob('*.json'))+list(PORT.glob('*.md')):
    b=f.read_bytes()
    if b'\r\n' in b: f.write_bytes(b.replace(b'\r\n',b'\n'))
subprocess.check_call(['patchelf','--set-rpath','$ORIGIN/libs.aarch64',str(PORT/'sdrpp.aarch64')])
for o in LIBS.iterdir(): subprocess.check_call(['patchelf','--set-rpath','$ORIGIN',str(o)])
for o in (PORT/'modules').glob('*.so'): subprocess.check_call(['patchelf','--set-rpath','$ORIGIN/../libs.aarch64',str(o)])
elfs = [PORT/'sdrpp.aarch64']+sorted(LIBS.iterdir())+sorted((PORT/'modules').glob('*.so'))
vers = set()
for o in elfs:
    d = o.read_bytes()
    assert d[:6]==b'\x7fELF\x02\x01' and int.from_bytes(d[18:20],'little')==183, o
    assert not re.search(r'NEEDED.*\[lib(OpenGL|GLX|GLdispatch)\.so', sh('readelf','-d',str(o))), o
    vers |= set(re.findall(r'Name: (GLIBC_[0-9.]+)', sh('readelf','--version-info',str(o))))
info = {'port_version':'0.9-wayland-gles','device':DEV,'target_cpu':CPU,'launcher':'direct, native Wayland (GLFW 3.4, no XWayland, no Westonpack)','cross_build':'clang + Debian 10 arm64 sysroot (no Docker)','modules':sorted(MODS),
  'minimum_glibc_symbols':max(vers,key=lambda v:tuple(map(int,v[6:].split('.')))),'external_libraries':sorted(ext),'bundled_libraries':sorted(seen),
  'source_commit':sh(*git_args(),'rev-parse','HEAD').strip(),'device_tested':False}
(PORT/'build-info.json').write_text(json.dumps(info,indent=2)+'\n')
for f in (PORT/'run-app.sh', PORT/'sdrpp.aarch64'): f.chmod(0o755)
dist = OUT/'dist'; dist.mkdir()
z = dist/('sdrpp-'+DEV+'-gles.zip')
with zipfile.ZipFile(z,'w',zipfile.ZIP_DEFLATED) as zf:
    for p in sorted(STAGE.rglob('*')):
        if p.is_file():
            zi = zipfile.ZipInfo.from_file(p, p.relative_to(STAGE)); zi.compress_type = zipfile.ZIP_DEFLATED
            zf.writestr(zi, p.read_bytes())
(dist/'SHA256SUMS').write_text(hashlib.sha256(z.read_bytes()).hexdigest()+'  sdrpp-'+DEV+'-gles.zip\n')
print(json.dumps(info,indent=1)); print(z, z.stat().st_size)

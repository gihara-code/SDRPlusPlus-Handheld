# Cross-build do SDR++ Handheld (sem Docker)

Scripts usados para compilar e empacotar o SDR++ Handheld para aparelhos aarch64 a partir
do Windows, usando o WSL (Ubuntu, como root) com clang/lld e um sysroot Debian 10 (glibc 2.28).
Foram escritos para a maquina onde nasceram: os caminhos (`/mnt/c/DEV/...`, `/opt/x55/...`) estao
fixos nos scripts e precisam ser ajustados em outro computador.

## Ordem
1. `setup-sysroot.sh` - sysroot arm64 em `/opt/x55/sdrpp-sysroot` (mmdebstrap).
2. `add-wayland-sysroot.sh`, `fix-wl-headers.sh`, `build-glfw34.sh` - GLFW 3.4 com Wayland.
3. `build-sdrpp-<x55|airx|r36s>.sh` - build com GL desktop (GLFW X11, Westonpack/XWayland).
4. `build-sdrpp-<x55|airx|r36s>-gles.sh` - build com `-DOPT_BACKEND_GLFW_GLES=ON`
   (Wayland nativo + OpenGL ES 3).
5. `package-gles.py <x55|airx|r36s>` - monta o zip do pacote GLES (usa `launcher-gles.sh.in`).
   `package-x55.py`, `package-airx.py`, `package-r36s*.py` sao os empacotadores dos builds antigos.

CPU por aparelho (nos arquivos `sdrpp-*-toolchain.cmake`): X55 `cortex-a55` (ARMv8.2; nao roda em
A73/A35), Air X `cortex-a73`, R36S `cortex-a35` (ARMv8.0). Confira com `check-isa*.sh`.

## Testes no aparelho
`measure.sh`, `airx-test.sh`, `airx-gdb.sh`, `airx-ab.sh`, `airx-all.sh`, `airx-weston.sh`
(CPU, gdb e comparacao entre XWayland, Westonpack e Wayland nativo). Veja os IPs/caminhos antes de usar.

## Armadilhas
- Checkout Windows com CRLF quebra scripts no aparelho: normalize para LF.
- No Git Bash, chame o WSL com `MSYS_NO_PATHCONV=1` e passe scripts por arquivo (`$VAR` some em `bash -c`).
- Nunca encerre o Westonpack com `pkill`: deixa mounts em `/usr/lib/libGL*` e `/tmp/weston`.
- Estado: os pacotes GLES so foram testados no ROCKNIX (Air X e R36S, abrindo o app); X55 sem teste.

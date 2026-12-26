# Cross-build do SDR++ Handheld (sem Docker)

Scripts usados para compilar e empacotar o SDR++ Handheld para aparelhos aarch64 a partir
do Windows, usando o WSL (Ubuntu, como root) com clang/lld e um sysroot Debian 10 (glibc 2.28).
O codigo-fonte e localizado a partir da pasta dos proprios scripts; os pacotes saem em
`../SDRPlusPlus-Handheld-build/`, ao lado do repositorio. Os caminhos `/opt/x55/...` (dentro do
WSL) continuam fixos.

## Ordem
0. `setup-host.sh` - ferramentas do Ubuntu no WSL (como root). No Windows, antes:
   `wsl --install -d Ubuntu` em um PowerShell de administrador e reiniciar.
1. `setup-sysroot.sh` - sysroot arm64 em `/opt/x55/sdrpp-sysroot` (mmdebstrap).
2. `add-wayland-sysroot.sh`, `fix-wl-headers.sh`, `build-glfw34.sh` - GLFW 3.4 com Wayland.
3. `build-sdrpp-<x55|airx|r36s>.sh` - build com GL desktop (GLFW X11, Westonpack/XWayland).
4. `build-sdrpp-<x55|airx|r36s>-gles.sh` - build com `-DOPT_BACKEND_GLFW_GLES=ON`
   (Wayland nativo + OpenGL ES 3).
5. `package-gles.py <x55|airx|r36s>` - monta o zip do pacote GLES (usa `launcher-gles.sh.in`).
   `package-x55.py`, `package-airx.py`, `package-r36s*.py` sao os empacotadores dos builds antigos.

CPU por aparelho (nos arquivos `sdrpp-*-toolchain.cmake`): X55 `cortex-a55` (ARMv8.2; nao roda em
A73/A35), Air X `cortex-a73`, R36S `cortex-a35` (ARMv8.0). Confira com `check-isa*.sh`.

`add-audio-codecs.sh` (chamado por `setup-sysroot.sh` e pelos `build-sdrpp-*-gles.sh`) acrescenta
libmp3lame, libFLAC e libogg do Debian 10 arm64 a um sysroot ja existente; nao faz nada se ja
estiverem la.

`build-volk.sh` (chamado pelos `build-sdrpp-*.sh`) compila o VOLK 3.1.2: o `libvolk1` do Debian 10
nao tem kernels NEON no arm64.

As bibliotecas compartilhadas (VOLK, rtl-sdr, rtaudio, GLFW) sao compiladas uma vez e servem aos tres
aparelhos, por isso usam sempre o toolchain ARMv8.0 do R36S.

## Testes no PC
`test.sh` - testes C++ de `ports/x55` e carregamento das bibliotecas dos pacotes GLES, sob
qemu-aarch64. Nao substitui o teste no aparelho.

## Testes no aparelho
`measure.sh`, `airx-test.sh`, `airx-gdb.sh`, `airx-ab.sh`, `airx-all.sh`, `airx-weston.sh`
(CPU, gdb e comparacao entre XWayland, Westonpack e Wayland nativo). Veja os IPs/caminhos antes de usar.

`bench.sh` (roda no aparelho) mede fps, CPU, memoria, temperatura e falhas de audio, com `perf`
opcional; restaura `conf/` e `log.txt` no fim.

### X55, FM estereo 2,4 MS/s, FFT 8192 a 15/s, 1280x720 (2026-12-23)
| Versao | fps | CPU (% de um nucleo) | Falhas de audio/min | Partida |
|---|---|---|---|---|
| 0.8 GL + Westonpack, VOLK 1.4 | 60 | 203-207 | 23-35 | 5,1 s |
| 0.8 GLES + Wayland, VOLK 1.4 | 60 | 200-203 | 20-21 | 1,5 s |
| 0.8 GLES + Wayland, VOLK 3.1.2 NEON | 60 | 135-137 | 0 | 1,5 s |

## Armadilhas
- Checkout Windows com CRLF quebra scripts no aparelho: normalize para LF.
- No Git Bash, chame o WSL com `MSYS_NO_PATHCONV=1` e passe scripts por arquivo (`$VAR` some em `bash -c`).
- Nunca encerre o Westonpack com `pkill`: deixa mounts em `/usr/lib/libGL*` e `/tmp/weston`.
- Estado dos pacotes GLES no ROCKNIX: X55 medido com `bench.sh` e confirmado em uso pelo dono do
  projeto (2026-12-23, sem roteiro por funcao); Air X e R36S so abrindo o app, antes do VOLK novo.

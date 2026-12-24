# Decisões e hipóteses

Uma entrada curta por experimento: data, hipótese, resultado, decisão. Não repita o que já foi descartado.

## Adotado
- **2026-12-23 - Compilar o VOLK 3.1.2 no cross-build.** O `libvolk1` do Debian 10 não tem NEON em arm64.
  X55: CPU 202,7% -> 136,8%, falhas de áudio 20,3 -> 0/min. Commit 5634672.
- **2026-12-23 - Bibliotecas compartilhadas sempre com o toolchain ARMv8.0** (servem aos três aparelhos).
- **2026-12-23 - GLES 3 + Wayland nativo:** adotado pela partida (5,1 -> 1,5 s) e por dispensar o Westonpack,
  não por CPU.

## Descartado
- **"GLES/Wayland reduz a CPU" no X55:** falso; 202,7% contra 206,0%.
- **FFT menor (2048 a 10/s) como forma de poupar CPU** (versão antiga, X55): 218,6% contra 206,0%.
  Não repetir sem hipótese nova.
- **Sem waterfall** (versão antiga, X55): 202,6%, ganho dentro de 2%.

## Observações (versão antiga, antes do NEON)
- Mono: 199,7% e 0,5 falhas/min. 30 fps: 195,3% e 5,5/min. 1,024 MS/s: 191,2% e 20,5/min.
  Econômico (tudo junto): 184,1% e 0/min. São paliativos de configuração, não otimização de código.

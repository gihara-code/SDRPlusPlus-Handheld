# Decisões e hipóteses

Uma entrada curta por experimento: data, hipótese, resultado, decisão. Não repita o que já foi descartado.

## Adotado
- **2026-12-23 - Compilar o VOLK 3.1.2 no cross-build.** O `libvolk1` do Debian 10 não tem NEON em arm64.
  X55: CPU 202,7% -> 136,8%, falhas de áudio 20,3 -> 0/min. Commit 5634672.
- **2026-12-23 - Bibliotecas compartilhadas sempre com o toolchain ARMv8.0** (servem aos três aparelhos).
- **2026-12-23 - GLES 3 + Wayland nativo:** adotado pela partida (5,1 -> 1,5 s) e por dispensar o Westonpack,
  não por CPU.

- **2026-12-23 - Testes de referência do DSP** (`ports/x55/test_dsp_reference.cpp`, ex-item 3): 16 casos contra
  referência em double, passam sob qemu, revisados. Limites no nível de arredondamento (~2x o medido), para
  mudanças que preservam a matemática; aproximações exigem critério próprio antes. Não cobrem PLL, `Delay`,
  matriz L/R, de-ênfase, `BroadcastFM` completo nem troca de taps em execução. Não rodaram em aparelho.

## Descartado
- **"GLES/Wayland reduz a CPU" no X55:** falso; 202,7% contra 206,0%.
- **FFT menor (2048 a 10/s) como forma de poupar CPU** (versão antiga, X55): 218,6% contra 206,0%.
  Não repetir sem hipótese nova.
- **Sem waterfall** (versão antiga, X55): 202,6%, ganho dentro de 2%.
- **2026-12-23 - Resampler de 593750 taps (ex-item 4):** é o `rdsResamp` do `BroadcastFM` (250 kHz -> 5 kHz,
  119 taps por fase). Com RDS desligado é criado, mas não processa. Taps mais banco polifásico somam ~4,8 MB
  (calculado pelo código, não medido), ~1,5% do RSS: abaixo do limiar de 5%. Com RDS ligado, o estágio
  polifásico faz ~0,6 M multiplicações/s; o custo do predecimador e do resto da cadeia RDS não foi estimado.
  Sem mudança no código.

## Observações
- **2026-12-23:** no RDS, `RationalResampler::reconfigure` arredonda 7812,5 Hz para 7813; a saída real é
  ~4999,68 Hz (-0,0064%), dentro do limite de 0,01% do código.

## Observações (versão antiga, antes do NEON)
- Mono: 199,7% e 0,5 falhas/min. 30 fps: 195,3% e 5,5/min. 1,024 MS/s: 191,2% e 20,5/min.
  Econômico (tudo junto): 184,1% e 0/min. São paliativos de configuração, não otimização de código.

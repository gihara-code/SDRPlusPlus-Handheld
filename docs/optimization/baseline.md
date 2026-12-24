# Baseline

Referência para comparar otimizações. Números completos em `results.csv`; atualize aqui só quando a referência mudar.

## Condições
FM estéreo em 101,5 MHz, RTL2832U (FC0013), 2,4 MS/s, FFT 8192 a 15/s, `maxFrameRate` 0, waterfall ligado.
CPU em % de **um** núcleo. A temperatura depende da ordem das rodadas.

## X55 (RK3566, Cortex-A55, 1280x720) - referência atual
Rótulo `gles-neon` (commit 5634672: GLES + Wayland + VOLK 3.1.2 NEON), 183 s, 2026-12-23.

| Métrica | Valor |
|---|---|
| fps | 60 |
| CPU do processo | 136,8% |
| CPU do sistema (4 núcleos) | 54,2% |
| Falhas de áudio por minuto | 0 |
| RSS | 310 MB |
| Temperatura máxima da CPU | 63,3 °C |
| Partida até o áudio | 1,5 s |

Threads (% de um núcleo): DSP principal 46, segunda DSP 22, interface 18, outras 9 e 9, mali-cmar 5.

`perf`, 20 s: `volk_32fc_x2_dot_prod_32fc_neon` 15,2%; `volk_32f_x2_dot_prod_32f_neonopts` 12,4%;
`volk_32fc_32f_dot_prod_32fc_neon_unroll` 11,6%; `volk_32fc_32f_dot_prod_32fc_a_neon` 6,9%;
`atan2f` 2,6%; `ImDrawList::AddPolyline` 2,3%.

A baseline usou a configuração do usuário. `bench.py` passa a fixar uma cópia (`conf.bench`) na pasta
experimental; a primeira rodada por ele deve confirmar esta referência.

## R36S (RK3326, Cortex-A35, 640x480) - sem baseline
Só um teste de abertura, sem RTL-SDR: 30 fps, 15% de CPU. Não serve como referência.
A única porta USB está com o Wi-Fi: medir com rádio exige hub USB.

## Mangmi Air X (SD662, Cortex-A73) - sem baseline
Nunca acessado a partir deste PC.

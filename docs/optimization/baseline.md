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

## R36S (RK3326, Cortex-A35, 640x480) - referência provisória, sem baseline do `bench.py`
Perfil gravado no aparelho (`profile-install`/`profile-fetch`), 2026-12-24, depois do filtro de canal no
reamostrador (commit 40e9734): FM estéreo com RDS, 1,024 MS/s, FFT **2048**, ~10 min. Detalhes em `threads.md`.

| Métrica | Valor |
|---|---|
| fps | 30 |
| Soma das threads | 160,5% de um núcleo |
| `BroadcastFM` / `RxVFO` / interface | 57,4 / 36,0 / 11,4% |
| Falhas de áudio por minuto | 0 |
| Temperatura máxima | 81,9 °C |
| Clock | 1296 MHz em 52/52 amostras |

Falta: RSS, e o padrão atual de FFT 8192. A única porta USB é dividida entre Wi-Fi e rádio: `bench.py run`
(precisa de rede) exige hub USB; o perfil acima não.

## Mangmi Air X (SD662, Cortex-A73) - sem baseline
Nunca acessado a partir deste PC.

## RG35XX H (H700, Cortex-A53, 640x480, ROCKNIX) - referência atual
Rótulo `padrao-fm-estereo` (pacote do commit 40e9734), 180 s, 2026-12-25: FM estéreo com RDS, 104,1 MHz,
FC0013, 1,024 MS/s, FFT 8192 a 10/s, com `--threads --perf`.

| Métrica | Valor |
|---|---|
| fps | 30 |
| CPU do processo | 93,1% de um núcleo |
| CPU do sistema (4 núcleos) | 31,0% |
| Falhas de áudio por minuto | 0 |
| RSS | 349 MB |
| Temperatura máxima da CPU | 46,3 °C (clock médio 1416 MHz) |
| Partida até o áudio | 1,9 s |

Threads: `BroadcastFM` 33,4%, interface 20,4%, `RxVFO` 19,1%.

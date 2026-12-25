# Baseline

Referência para comparar otimizações. Números completos em `results.csv`; atualize aqui só quando a referência mudar.

## Condições
FM estéreo em 101,5 MHz, RTL2832U (FC0013), 2,4 MS/s, FFT 8192 a 15/s, `maxFrameRate` 0, waterfall ligado.
CPU em % de **um** núcleo. A temperatura depende da ordem das rodadas.

## X55 (RK3566, Cortex-A55, 1280x720) - referência atual
Rótulo `dsp-40e9734` (pacote do commit 40e9734, instalação EXP), 183 s, 2026-12-25, FM estéreo com RDS em
104,4 MHz (configuração copiada de `sdrpp-x55-gles`), com `--perf`.

| Métrica | Valor | Anterior (`gles-neon`, 5634672) |
|---|---|---|
| fps | 60 | 60 |
| CPU do processo | 106,5% | 136,8% |
| CPU do sistema (4 núcleos) | 45,5% | 54,2% |
| Falhas de áudio por minuto | 0 | 0 |
| RSS | 241 MB | 310 MB |
| Temperatura máxima da CPU | 48,9 °C | 63,3 °C (depende da ordem das rodadas) |
| Partida até o áudio | 1,5 s | 1,5 s |

Threads (% de um núcleo): `BroadcastFM` 26,3, `RxVFO` 18,2, interface 17,6, `rtlsdr-usb` 8,8, mali-cmar 5,3.
A anterior usou 101,5 MHz e a configuração do usuário. A causa da queda de RSS não foi investigada.

`perf`, 20 s: `volk_32fc_32f_dot_prod_32fc` 28% (duas variantes NEON); `volk_32f_x2_dot_prod_32f` 4,4%;
`atan2f` 3,2%; `ImDrawList::AddPolyline` 3,0%.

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

## Mangmi Air X (SD662, Cortex-A73, 1920x1080) - referência atual
Rótulo `dsp-40e9734` (pacote do commit 40e9734, instalação EXP), 183 s, 2026-12-25: FM estéreo com RDS,
100,0 MHz (configuração copiada de `sdrpp-airx`), 2,4 MS/s, FFT 8192 a 15/s, `maxFrameRate` 0, com `--perf`.

| Métrica | Valor |
|---|---|
| fps | 60 |
| CPU do processo | 58,3% de um núcleo |
| CPU do sistema | 12,3% |
| Falhas de áudio por minuto | 0 |
| RSS | 311 MB |
| Temperatura máxima da CPU | 60,6 °C (clock médio 2016 MHz) |
| Partida até o áudio | 1,5 s |

Threads (% de um núcleo): `BroadcastFM` 14,6, interface 13,1, `RxVFO` 11,0, `rtlsdr-usb` 4,2.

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

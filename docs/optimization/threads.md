# Threads e núcleos (RK3326 e RK3566)

Estado em 2026-12-24: uma medição por thread (R36S, FM estéreo com RDS). Os outros modos e o X55 faltam.

## Inventário (leitura do código)
| Nome da thread | Função | Onde |
|---|---|---|
| `principal(ui)` | interface ImGui e desenho (nome não é alterado: é o do processo) | main |
| `rtlsdr-usb` | eventos da libusb e conversão uint8 -> complexo | `rtl_sdr_source` |
| `<Classe>` ou `<Classe>:<tipo>` | uma por bloco `dsp::block` ativo (decimador, splitter, VFO, demodulador, de-ênfase, resampler, RDS...) | `dsp/block.h` |
| `fft-reshape`, `fft-ring` | preparo dos quadros da FFT | `dsp/buffer/reshaper.h` |
| `Handler:<tipo>` | cálculo da FFT (e o fim da cadeia RDS) | `iq_frontend.cpp`, `wfm.h` |
| `audio-fifo`, `audio-cb` | enfileira o áudio; callback do RtAudio | `audio_sink` |
| `config-save` | grava a configuração | `config.cpp` |

Threads do driver Mali e de bibliotecas herdam o nome do processo. NB, FM IF e squelch só criam thread quando ligados.

Filas: `dsp::stream` (dois buffers; `swap` bloqueia o produtor e `read` o consumidor) e `JitterFifo` no áudio.
Locks entre interface e DSP: `latestFFTMtx`, `buf_mtx` e `smoothingBufMtx` (waterfall), `groupMtx` (RDS), `ctrlMtx`
(troca de modo e VFO).

## Como medir
`threadstat.sh` amostra `/proc` a cada 2 s: CPU por thread e por núcleo, núcleo em que a thread está, migrações,
trocas de contexto, espera na fila do escalonador, frequência, temperatura e potência (só em bateria).

```
# X55, com rede e rádio ao mesmo tempo
python tools/optimization/bench.py run --device x55 --label auto-wfm --threads --mode wfm --perf
# R36S (uma porta USB): instala "SDR++ R36S PERFIL.sh", que grava no aparelho; depois busca
python tools/optimization/bench.py profile-install --device r36s
python tools/optimization/bench.py profile-fetch --device r36s
```

Experimentos sem recompilar: `--pin "Regra=núcleos;..."`, `--prio "Regra=rr:20|fifo:10|nice:-5;..."`,
`--env SDRPP_AUDIO_BUFFER_MS=...`, `--env SDRPP_AUDIO_FIFO_MS=...`.

## Plano de comparação
| # | Variante | Como |
|---|---|---|
| 1 | Escalonamento automático (referência) | sem opções |
| 2 | Afinidade por thread | `--pin`, definido a partir do resultado de 1 |
| 3 | Interface separada do DSP | `--pin "principal=0;sdrpp*=0;*=1-3"` |
| 4 | Outra divisão dos estágios DSP | exige código; depois de 1 |
| 5 | Prioridades | `--prio` em `audio-cb`, `audio-fifo`, `rtlsdr-usb` e na thread DSP mais pesada |
| 6 | Buffers | `--env` |

Adotar só com os critérios do `CLAUDE.md`. Uma variável por vez.

## Ainda não coberto
- Espera nas filas `dsp::stream` e latência ponta a ponta: exigem instrumentação no código.
- Contenção de mutex: só indireta (trocas voluntárias); falta ver se o kernel tem `perf lock`.
- R36S: há `perf`, `mpstat`, `taskset` e `chrt`; não há `pidstat`. O kernel não expõe eventos `sched:*` nem
  `lock:*`: sem `perf sched` e sem `perf lock`. Migrações vêm de `/proc/<tid>/sched`.
- R36S: a bateria não informa corrente nem tensão, então **não há medida de consumo** por software.
- X55: disponibilidade ainda não verificada.

## Observado no R36S sem rádio (só valida o coletor)
35 threads; CPU a 1296 MHz. `audio-cb` roda com prioridade normal; `data-loop.0` (PipeWire) em tempo real.

## Resultados por modalidade
Resumo do `threadstat.py`. Linhas vazias não foram medidas.

| Modalidade | Aparelho | Variante | CPU total | Thread mais pesada | Núcleos (%) | Falhas/min | Temp. | Potência |
|---|---|---|---|---|---|---|---|---|
| AM | X55 / R36S | | | | | | | |
| SSB (USB) | X55 / R36S | | | | | | | |
| CW | X55 / R36S | | | | | | | |
| NFM | X55 / R36S | | | | | | | |
| FM estéreo com RDS | R36S | automático, 1,024 MS/s | 234% | `BroadcastFM` 82% | 70-78 por núcleo | 31-35 (18 no 1º min) | 89 °C | sem leitura |
| FM estéreo com RDS | X55 | | | | | | | |

### R36S, FM estéreo com RDS (104,2 MHz, 120 s, com o filtro piloto novo)
| Thread | CPU (% de um núcleo) | Espera no escalonador (ms/s) | Migrações/s | Trocas involuntárias/s |
|---|---|---|---|---|
| `BroadcastFM` | 81,8 | 104 | 68 | 360 |
| `RxVFO` | 45,0 | 81 | 76 | 214 |
| `Handler:complex` (FFT, provável) | 32,0 | 46 | 10 | 133 |
| `principal(ui)` | 12,9 | 49 | 22 | 135 |
| `RationalResampl` | 12,2 | 110 | 68 | 147 |
| `rtlsdr-usb` | 11,6 | 106 | 100 | 171 |

- **Redução térmica:** 1008 MHz em 23 de 50 amostras (máximo 1296), 84-89 °C, mesmo com governor `performance`.
- `BroadcastFM` soma ~92% de um núcleo entre rodar e esperar vez: é o gargalo sequencial.
- A carga se espalha bem entre os núcleos sem afinidade fixa; há muitas migrações (efeito não medido).
- `Handler:complex` gasta ~35 ms de CPU por quadro, muito para FFT de 2048: causa a confirmar com `perf`.

### Funções (`perf`, 20 s, repetição da mesma condição: 31-35 falhas/min em 16 min)
| Thread | Função | Amostras | ~% de um núcleo | O que é |
|---|---|---|---|---|
| `BroadcastFM` | `volk_32f_x2_dot_prod_32f` | 14,1% | 33 | passa-baixa de áudio L e R (237 taps a 250 kHz) |
| `BroadcastFM` | `volk_32fc_32f_dot_prod_32fc` | 12,9% | 30 | filtro piloto (317 taps) |
| `RxVFO` | `volk_32fc_32f_dot_prod_32fc` | 15,4% | 36 | filtro e reamostragem do canal |
| `RationalResampl` | idem | 2,9% | 7 | 250 kHz -> 48 kHz do áudio |
| `BroadcastFM` | `atan2f` | 2,1% | 5 | demodulação |

A thread da FFT não aparece por função (provável biblioteca sem símbolos); o próximo perfil soma por biblioteca.

### Depois do passa-baixa com decimação (mesma condição, 8,5 min, 0 falhas de áudio)
| Thread | CPU antes | CPU depois |
|---|---|---|
| `BroadcastFM` | 81,8 | 58,3 |
| `RxVFO` | 45,0 | 45,8 |
| `Handler:complex` (FFT, quase toda em `libfftw3f`) | 32,0 | 36,2 |
| `principal(ui)` | 12,9 | 11,2 |
| `RationalResampl` | 12,2 | 6,0 |
| Total | 234 | 207 |

Núcleos 65-67%. Clock: 1296 MHz em 50 de 51 amostras (antes 27 de 50). Temperatura máxima 85,8 °C.

As medições do R36S acima usavam, na prática, FFT de **65536** pontos, e não os 2048 configurados (`decisions.md`).

### Depois da correção do tamanho da FFT (FFT 2048, ~14 min, 0 falhas de áudio)
`Handler:complex` 36,2 -> 0,9%; `BroadcastFM` 57,3; `RxVFO` 44,6; interface 10,6; soma 207 -> 166%;
núcleos 54-57%; 1296 MHz em todas as amostras; temperatura máxima 82,3 °C.

## Auditoria NEON da `BroadcastFM` (R36S, FM estéreo com RDS, 1,024 MS/s; thread com 57% de um núcleo)
Percentuais de um núcleo, convertidos das amostras do `perf` (perfil 20261224-081704).

| Operação | Implementação | % |
|---|---|---|
| FIR do piloto (317 taps) | NEON, `volk_32fc_32f_dot_prod_32fc` | ~31 |
| FIRs de áudio L/R (decimação 5) e do resampler do RDS | NEON, `volk_32f_x2_dot_prod_32f` | ~8 |
| `atan2f` (discriminador e PLL) | **escalar**, libm, uma chamada por amostra | ~5,5 |
| `sinf`/`cosf` do PLL | **escalar**, libm (parcela inferida) | ~3,4 |
| Fase, ganho e filtro de malha | **escalar**, em `process` | ~3 |
| Conversões, conjugado, multiplicações, soma/diferença | NEON, kernels VOLK | ~2 |

`BroadcastFM::process` no `radio.so` não tem aritmética float vetorial própria: o NEON vem todo da libvolk. O Clang
não vetoriza o discriminador por causa da chamada a `atan2f`. Não verificado: `volk_config` no aparelho e ramo mono.

### Depois do filtro de canal dentro do reamostrador (FFT 2048, ~10 min, 0 falhas de áudio)
`RxVFO` 44,6 -> 36,0%; `BroadcastFM` 57,4; interface 11,4; soma 166 -> 160,5%; temperatura máxima 81,9 °C.

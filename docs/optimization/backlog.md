# Backlog de otimização

Em ordem de prioridade. Ao concluir ou descartar um item, registre em `decisions.md` e remova daqui.
"Evidência" é o que foi observado; ganho não medido é hipótese.

| # | Item | Evidência | Agente | Métrica / critério |
|---|---|---|---|---|
| 15 | R36S: temperatura | Máximo de 81,9 °C e 1296 MHz em 52/52 amostras com FFT 2048 (antes 86 °C); falta medir com 8192 (ver também item 11) | benchmark | temperatura, clock em uso longo |
| 13 | `log.txt` truncado ao encerrar o app | R36S, 2026-12-23: log cortado no meio de uma linha, ~15 min perdidos | build-engineer | `stdout` por linha (ex.: `stdbuf -oL` no launcher); log completo após encerrar por sinal |
| 1 | Baseline do R36S (antiga `-wayland` e VOLK NEON) | Há só perfis por thread (`baseline.md`); `bench.py run` exige hub USB | benchmark | CPU, falhas/min, fps, RSS |
| 2 | Baseline do Air X | Sem medição; falta o endereço | benchmark | idem |
| 6 | `volk_profile` por aparelho | Aparecem variantes `neon`, `neon_unroll`, `a_neon`; não se sabe se são as mais rápidas | build-engineer | CPU do processo |
| 7 | Flags de build: LTO e depois PGO | Hoje só `-O3 -mcpu`; não testado | build-engineer | CPU, tamanho, tempo de build |
| 8 | `atan2f` escalar (discriminador e PLL) | ~5,5% de um núcleo no R36S (`threads.md`); ganho provável 3-4 pontos; definir antes o erro aceitável; a VOLK 3.1.2 não tem atan2 NEON | dsp-engineer, reviewer | erro máx./RMS, separação estéreo, CPU da `BroadcastFM` |
| 17 | `sinf`/`cosf` do PLL do piloto | ~3,4% de um núcleo; `sincosf` primeiro (risco baixo, 1-1,5 ponto); cálculo em lote depois (2-2,5 pontos) | dsp-engineer | saída idêntica ou quase; CPU |
| 9 | Memória do caminho GLES | RSS ~300 MB contra ~200 MB no Westonpack; aparelhos de 1 GB | graphics-engineer | RSS |
| 10 | Custo de desenho (polilinha do espectro, quadros redundantes) | `AddPolyline` 2,3%, `libmali` 5,6%; na versão antiga, 30 fps poupou ~11% de um núcleo | graphics-engineer | CPU, GPU, fps |
| 11 | Governor `performance` do launcher GLES | Força CPU e GPU no máximo; consumo não medido | benchmark | falhas/min, temperatura, consumo na bateria |

Fora do escopo de desempenho (defeito visual): os rótulos do eixo de frequência sobrepõem o waterfall em 1280x720.

# Backlog de otimização

Em ordem de prioridade. Ao concluir ou descartar um item, registre em `decisions.md` e remova daqui.
"Evidência" é o que foi observado; ganho não medido é hipótese.

| # | Item | Evidência | Agente | Métrica / critério |
|---|---|---|---|---|
| 12 | R36S: falhas de áudio em estéreo com RDS | 31-35 falhas/min; `BroadcastFM` 82% de um núcleo + 104 ms/s esperando; clock cai para 1008 MHz por temperatura (`threads.md`) | dsp-engineer | falhas/min em estéreo com RDS |
| 15 | R36S: redução térmica | 84-89 °C e 1008 MHz em quase metade das amostras com governor `performance` (ver também item 11) | benchmark | clock médio, temperatura, falhas/min |
| 16 | Custo da thread `Handler:complex` | 32% de um núcleo para ~10 quadros de FFT 2048 por segundo | graphics-engineer ou dsp-engineer | CPU da thread, temperatura |
| 14 | Dividir o demodulador estéreo entre núcleos | R36S em estéreo: ~215% de 400%, e antes do filtro piloto havia falhas com núcleos livres; o `BroadcastFM` inteiro roda numa única thread. Ferramentas e plano em `threads.md`; falta medir nos aparelhos | architect, depois dsp-engineer | falhas/min, CPU da thread mais carregada, latência |
| 13 | `log.txt` truncado ao encerrar o app | R36S, 2026-12-23: log cortado no meio de uma linha, ~15 min perdidos | build-engineer | `stdout` por linha (ex.: `stdbuf -oL` no launcher); log completo após encerrar por sinal |
| 1 | Baseline do R36S (antiga `-wayland` e VOLK NEON) | Aparelho prioritário e mais fraco, sem medição; exige hub USB | benchmark | CPU, falhas/min, fps, RSS |
| 2 | Baseline do Air X | Sem medição; falta o endereço | benchmark | idem |
| 5 | Passa-baixa de áudio da FM com decimação (250 -> 50 kHz) | R36S: ~33% de um núcleo dentro da `BroadcastFM`, a thread saturada (`threads.md`) | dsp-engineer | falhas/min e CPU em estéreo com RDS; áudio igual na banda passante |
| 6 | `volk_profile` por aparelho | Aparecem variantes `neon`, `neon_unroll`, `a_neon`; não se sabe se são as mais rápidas | build-engineer | CPU do processo |
| 7 | Flags de build: LTO e depois PGO | Hoje só `-O3 -mcpu`; não testado | build-engineer | CPU, tamanho, tempo de build |
| 8 | `atan2f` na demodulação FM | 2,6% das amostras. O limite do teste (1,6e-6 rad) reprova um atan2 polinomial | dsp-engineer | CPU; antes, definir o erro aceitável para aproximações (ex.: SNR do áudio demodulado) |
| 9 | Memória do caminho GLES | RSS ~300 MB contra ~200 MB no Westonpack; aparelhos de 1 GB | graphics-engineer | RSS |
| 10 | Custo de desenho (polilinha do espectro, quadros redundantes) | `AddPolyline` 2,3%, `libmali` 5,6%; na versão antiga, 30 fps poupou ~11% de um núcleo | graphics-engineer | CPU, GPU, fps |
| 11 | Governor `performance` do launcher GLES | Força CPU e GPU no máximo; consumo não medido | benchmark | falhas/min, temperatura, consumo na bateria |

Fora do escopo de desempenho (defeito visual): os rótulos do eixo de frequência sobrepõem o waterfall em 1280x720.

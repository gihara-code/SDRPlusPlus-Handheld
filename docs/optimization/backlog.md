# Backlog de otimização

Em ordem de prioridade. Ao concluir ou descartar um item, registre em `decisions.md` e remova daqui.
"Evidência" é o que foi observado; ganho não medido é hipótese.

| # | Item | Evidência | Agente | Métrica / critério |
|---|---|---|---|---|
| 1 | Baseline do R36S (antiga `-wayland` e VOLK NEON) | Aparelho prioritário e mais fraco, sem medição; exige hub USB | benchmark | CPU, falhas/min, fps, RSS |
| 2 | Baseline do Air X | Sem medição; falta o endereço | benchmark | idem |
| 3 | Testes de referência do DSP (saída antes/depois: resampler, FIR, demod FM) | Não há teste numérico de filtros; necessário antes de mexer no DSP | dsp-engineer | erro máx. e RMS repetíveis em `test.sh` |
| 4 | Investigar o resampler de 593750 taps | Log: `predec: 32, interp: 5000, decim: 7813, taps: 593750` (provavelmente RDS, a confirmar) | explorer, depois dsp-engineer | CPU, RSS, memória de taps |
| 5 | Cadeia FIR do DSP principal e do secundário | ~46% das amostras do `perf` em produtos escalares VOLK; threads DSP somam ~68% de um núcleo | dsp-engineer (architect se exigir outro desenho) | CPU do processo |
| 6 | `volk_profile` por aparelho | Aparecem variantes `neon`, `neon_unroll`, `a_neon`; não se sabe se são as mais rápidas | build-engineer | CPU do processo |
| 7 | Flags de build: LTO e depois PGO | Hoje só `-O3 -mcpu`; não testado | build-engineer | CPU, tamanho, tempo de build |
| 8 | `atan2f` na demodulação FM | 2,6% das amostras | dsp-engineer | CPU, com erro de fase dentro do limite do item 3 |
| 9 | Memória do caminho GLES | RSS ~300 MB contra ~200 MB no Westonpack; aparelhos de 1 GB | graphics-engineer | RSS |
| 10 | Custo de desenho (polilinha do espectro, quadros redundantes) | `AddPolyline` 2,3%, `libmali` 5,6%; na versão antiga, 30 fps poupou ~11% de um núcleo | graphics-engineer | CPU, GPU, fps |
| 11 | Governor `performance` do launcher GLES | Força CPU e GPU no máximo; consumo não medido | benchmark | falhas/min, temperatura, consumo na bateria |

Fora do escopo de desempenho (defeito visual): os rótulos do eixo de frequência sobrepõem o waterfall em 1280x720.

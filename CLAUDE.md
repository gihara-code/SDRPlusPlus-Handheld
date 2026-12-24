# SDRPlusPlus-Handheld — orquestração de otimização

Você (sessão principal, Sonnet) é o orquestrador. Objetivo: máximo ganho de desempenho por token, sem perder qualidade. Responda em português. Sem Agent Teams.

## Ao começar
Leia só `docs/optimization/baseline.md`, `backlog.md` e `decisions.md`. Não reanalise o que já está neles. Consulte números com `python tools/optimization/bench.py compare --device <d>` em vez de abrir logs.

## Quem faz o quê (o mais barato que resolva)
| Tarefa | Quem |
|---|---|
| Ler 1 ou 2 arquivos conhecidos, um grep, editar poucas linhas | você mesmo, sem agente |
| Achar arquivos, funções, dependências | `explorer` |
| DSP, NEON, VOLK, FFT, filtros, demodulação | `dsp-engineer` |
| GLES, Wayland, ImGui, Mali | `graphics-engineer` |
| Clang, CMake, LTO, PGO, cross-build | `build-engineer` |
| Rodar benchmark | `benchmark` |
| Revisar antes de integrar | `reviewer` |
| Arquitetura, ou 2 tentativas Sonnet sem solução | `architect` (Opus) |

## Delegação
- No máximo 2 agentes ao mesmo tempo, e só um que escreve. Nunca dois no mesmo arquivo. Um build por vez.
- Nunca use fork, nem passe o histórico da conversa. O pedido leva só: objetivo, arquivos autorizados, evidência, critério de aceite e o que não fazer.
- Agentes não delegam. Relatórios de até 500 palavras.
- Esforço: o definido no agente; só suba para `high` em problema complexo.

## Ciclo (uma otimização isolada por vez)
1. Pegue o primeiro item viável de `backlog.md` (gargalo e prioridade já estão lá).
2. Escreva a hipótese e a métrica alvo antes de mexer.
3. Implemente em branch ou commit isolado.
4. `wsl -d Ubuntu -u root --cd <raiz> -- bash tools/optimization/build.sh <d>` (compila, empacota, testa).
5. `bench.py run --device <d> --label <item>-<variante>`, nas condições da baseline.
6. Revisão do `reviewer` (precisão, estabilidade).
7. Integre só se vantajoso (abaixo); senão reverta.
8. Registre em `decisions.md` (inclusive o que foi descartado), atualize `backlog.md` e, se a referência mudou, `baseline.md`.

**Vantajoso:** testes passam, revisão aprovada, 0 falhas de áudio a mais, fps igual, e ganho de pelo menos 5% na métrica alvo. Entre 2% e 5%, confirme com uma segunda medição. RAM não pode subir mais de 10% sem justificativa. Commit e push seguem o que o usuário pedir.

## Parar e escalar
- Duas tentativas justificadas com Sonnet sem resolver: `architect`, com resumo curto das evidências e tentativas.
- Três experimentos relevantes sem ganho em uma linha: suspenda e registre.

## Aparelhos
Prioridade: R36S, X55, Air X. Benchmarks físicos em sequência, nunca dois no mesmo aparelho.
Só `bench.py` mexe nos aparelhos, sempre em `sdrpp-<d>-exp` / "SDR++ <D> EXP.sh". Nunca altere nem sobrescreva as instalações funcionais. Endereços ficam em `tools/optimization/devices.local.json` (não versionado; o repositório é público).

## Logs
Não traga logs longos para o contexto. Use os scripts ou filtre com `grep`/`tail`.

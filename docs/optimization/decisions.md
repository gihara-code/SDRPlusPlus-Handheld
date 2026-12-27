# Decisões e hipóteses

Uma entrada curta por experimento: data, hipótese, resultado, decisão. Não repita o que já foi descartado.

## Adotado
- **2026-12-24 - Filtro de canal do VFO dentro do reamostrador** (só FM larga: saída >= 200 kHz e taxa
  intermediária <= 1,25x a de saída). Hipótese inicial: `RxVFO` cai de ~45% para ~33% de um núcleo no R36S (estimativa
  pela contagem de operações: ~67M -> ~48M multiplicações/s). Métrica: CPU da thread. Resposta em frequência
  igual à da cadeia anterior nos testes. De passagem: `FIR::setTaps` copiava memória sobreposta com `memcpy`
  e corrompia o histórico ao mudar a largura (visto em SSB); agora usa `memmove`.
  **Medido** no R36S (FM estéreo com RDS, FFT 2048, ~10 min): `RxVFO` 44,6 -> 36,0% de um núcleo; soma das
  threads 166 -> 160,5%; temp. máx. 82,3 -> 81,9 °C; 1296 MHz em 52/52; 30 fps; 0 falhas de áudio.
  Troca de largura do filtro testada depois no aparelho pelo usuário, sem problema relatado.
- **2026-12-24 - Respeitar o `fftSize` salvo** (`display.cpp`) e SNR com bins largos (`waterfall.cpp`).
  Hipótese inicial: a thread da FFT cai de ~33% de um núcleo para poucos por cento e o RSS diminui. Métrica: CPU da
  thread e RSS no R36S. Revisão aprovada. Ressalva: com 2048, a busca/scanner pode parar em ruído com zoom e
  perde sensibilidade a portadoras estreitas (estimativa); no R36S usar 8192.
  Padrão do R36S (`ports/r36s/config.json`): `fftSize` 8192 e piso -110 dB; vale só para instalação nova.

  **Como voltar ao visual anterior do R36S** (FFT de 65536, mais detalhe no zoom):
  no app, START > Settings > Menu detail = ADVANCED; START > Display > FFT size 65536, Level floor -120 dB,
  Level top 0 dB (fica salvo). No padrão do projeto: `fftSize` 65536 e `min` -120 em `ports/r36s/config.json`.
  Custo do visual anterior (R36S, 10 quadros/s):
  - CPU: medido, thread `Handler:complex` com 32-36% de um núcleo. Com 2048 caiu para 0,9%; com 8192 não foi
    medido (estimativa: poucos por cento).
  - Memória: calculado, o waterfall guarda 256 KB por linha, contra 32 KB com 8192 (dezenas de MB a mais).
  - Áudio: com 65536 e o passa-baixa decimado houve 0 falhas em 8,5 min de FM estéreo com RDS.
  - Temperatura: na mesma medição chegou a 86 °C.
  **Medido** no R36S (FM estéreo com RDS, 104,2 MHz, ~14 min, FFT **2048**, piso -110): thread da FFT
  36,2 -> 0,9% de um núcleo; soma das threads 207 -> 166%; CPU do processo ~210 -> ~165%; temp. máx. 85,8 -> 82,3 °C;
  1296 MHz em 52/52 amostras; 30 fps; 0 falhas de áudio. Com 8192 não foi medido. RSS não medido.
- **2026-12-24 - Passa-baixa de áudio da FM com decimação por 5** (250 -> 50 kHz, mesmos taps, com "Low Pass"
  ligado). R36S, FM estéreo com RDS, 104,2 MHz: falhas de áudio 31-35/min -> 0 em 8,5 min; `BroadcastFM` 81 -> 58%
  de um núcleo; processo 234 -> 207%; amostras a 1008 MHz 23/50 -> 1/51; temp. máx. 86-89 -> 86 °C; fps 30.
  A 48 kHz o áudio difere em até ~0,3 dB na faixa audível. Ressalva: trocar "Low Pass" tocando pode dar um estalo.
- **Dividir o estéreo em duas threads (ex-item 14):** suspenso; sem falhas e com folga na thread, não se justifica.
- **2026-12-24 - Filtro piloto com entrada real** (`dsp/filter/real_complex_fir.h`). R36S, FM estéreo sem RDS,
  104,2 MHz, ~9 min cada: NEON instalada 35-54 falhas de áudio/min; EXP 1 no primeiro minuto e 0 depois. As duas
  instalações só diferiam no `radio.so`. CPU do processo 209% -> 217% (a antiga descartava trabalho ao falhar,
  então esse número não mede o ganho). fps 30 nas duas. Falta medir com RDS ligado.
- **2026-12-23 - Compilar o VOLK 3.1.2 no cross-build.** O `libvolk1` do Debian 10 não tem NEON em arm64.
  X55: CPU 202,7% -> 136,8%, falhas de áudio 20,3 -> 0/min. Commit 5634672.
- **2026-12-23 - Bibliotecas compartilhadas sempre com o toolchain ARMv8.0** (servem aos três aparelhos).
- **2026-12-23 - GLES 3 + Wayland nativo:** adotado pela partida (5,1 -> 1,5 s) e por dispensar o Westonpack,
  não por CPU.

- **2026-12-23 - Testes de referência do DSP** (`ports/x55/test_dsp_reference.cpp`, ex-item 3): 16 casos contra
  referência em double, passam sob qemu, revisados. Limites no nível de arredondamento (~2x o medido), para
  mudanças que preservam a matemática; aproximações exigem critério próprio antes. Não cobrem PLL, `Delay`,
  matriz L/R, de-ênfase, `BroadcastFM` completo nem troca de taps em execução. Não rodaram em aparelho.

## RG35XX H
- **2026-12-25 - Primeiro teste no aparelho** (ex-item 18): abre, recebe FM a 30 fps e 0 falhas de áudio em 3 min.
  Números em `baseline.md`. O áudio não foi ouvido.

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
- **2026-12-24 - FFT do tamanho errado:** `display.cpp` procura o `fftSize` salvo só nos 7 primeiros de 10
  tamanhos; 4096, 2048 e 1024 viram 65536 na partida. O R36S, configurado com 2048, calculava 65536 a 10/s.
  A FFTW 3.3.8 do pacote tem NEON. Isso também explica o ensaio "FFT 2048" do X55 (abaixo), que comparou
  65536 com 8192: a conclusão de que FFT menor não ajuda não vale. Corrigido (ver "Adotado").
- **2026-12-23 - R36S NEON, uso normal** (`log.txt`, não é baseline): 1,024 MS/s, FFT 2048 a 10/s, 30 fps.
  Falhas de áudio 16 e 12 nos dois primeiros minutos, 0 nos três seguintes; CPU 224%, 180% e depois 160% de um
  núcleo. Estado de estéreo/RDS nesses minutos desconhecido.
- **2026-12-23:** o `log.txt` perde o fim quando o app é encerrado por sinal: o `stdout` vai para um `tee` com
  buffer de 4 KB. Sair pelo menu (START > Exit > Close application) grava tudo (confirmado no R36S).
- **2026-12-23 - R36S, teste dos cliques** (blocos de ~1 min, janelas de 60 s que misturam blocos): estéreo com
  RDS 47 e 54 falhas/min (CPU 212%); estéreo majoritariamente sem RDS 47 (215%); mono, RDS ligado e desligado
  misturados, 19 (197%). Mono sem RDS sozinho não foi medido. Pelo código, estéreo ou RDS ligam o filtro piloto
  (317 taps complexos sobre dados complexos a 250 kHz, com parte imaginária zero) e o PLL.
- **2026-12-23:** no RDS, `RationalResampler::reconfigure` arredonda 7812,5 Hz para 7813; a saída real é
  ~4999,68 Hz (-0,0064%), dentro do limite de 0,01% do código.

- **2026-12-25 - interface 640x480** (`display-640`, RG35XX H): faixa do band plan com 6 px sem texto e bordas do
  filtro sempre marcadas no waterfall. 30 fps, 0 falhas/min, CPU 89,1% (referência 93,1%), RSS 342 MB. É mudança
  de legibilidade, não de desempenho. Revisão aprovada; ressalva: em filtro de ~1 px as duas marcas se sobrepõem.

- **2026-12-25 - ajuste automático de nível** (`display-640`): ao abrir, ao trocar de banda ou a pedido; piso no
  percentil 10 - 5 dB, topo no percentil 99 + 10 dB, mínimo 40 dB. Revisão aprovada. Conferido depois com rádio no RG35XX H (HF e FM).

- **2026-12-26 - margens do gráfico** (`display-640`): espaço dos rótulos calculado pela fonte (720p/1080p); com fonte 16
  nada muda. Compila para os quatro aparelhos. Telas conferidas sem sinal no R36S (640x480) e X55 (720p): sem sobreposição; no X55 o último rótulo de frequência passa da borda direita. 1080p não conferido. X55 com sinal (`display-640`, 180 s, `--perf`, 104,4 MHz, dongle FC0013): 60 fps, 0 falhas/min, CPU 110,7% (ref. 106,5%), sistema 44,2% (45,5%), RSS 253 MB (241 MB). Air X 1080p conferido com sinal: com o espectro desligado os rótulos se sobrepunham (altura aplicada fora da fonte da tela); corrigido e conferido com o espectro ligado e desligado. Air X, 180 s, `--perf`, `b6a99bb`, dongle FC0013: 60 fps, 0 falhas/min, CPU 69,8% e 62,2% em duas medições (ref. 58,3%), sistema 13,2% e 12,1% (12,3%), RSS 297-301 MB.

- **2026-12-26 - modo econômico da CPU (R36S)**: launcher com "ECO" no nome usa o governor `ondemand` na CPU (GPU segue
  `performance`); o padrão não muda. **Não medido** (o usuário vai testar). Para virar padrão: menos calor e 0 falhas a mais.

- **2026-12-26 - gravador, controles e metadados (0.9, branch `feature/handheld-controls-recording`)**, RG35XX H: sem gravar, CPU igual (90,1%); WAV +2 pontos, MP3 +8 a +9, FLAC 0-5 +3 a +5, FLAC 8 +19; 30 fps e 0 falhas/min em todos; RSS até +16 MB (+5%). Padrões: MP3 128 e FLAC 0; FLAC 8 não compensa (16% de um núcleo para ~16% menos bytes que o nível 0). Tabela em `docs/handheld-controls-recording.md`.
- **2026-12-26 - PI do RDS só após 3 grupos iguais**: o decodificador aceita um grupo corrigido, e ruído virava PI aleatório nos metadados e na tela.

- **2026-12-26 - três revisões do 0.9 (Opus)**: 22 achados corrigidos, mais 6 de uma revisão das correções. Codecs de gravação viraram opt-in (`OPT_RECORDER_CODECS`), ligado nos builds GLES. No RG35XX H (`v09-reviewfix`, WAV, divisão a cada 2 MB, ressintonia): 30 fps, 0 falhas/min, partes somando 20 s e 14 s, 0 amostras perdidas.

## Observações (versão antiga, antes do NEON)
- Mono: 199,7% e 0,5 falhas/min. 30 fps: 195,3% e 5,5/min. 1,024 MS/s: 191,2% e 20,5/min.
  Econômico (tudo junto): 184,1% e 0/min. São paliativos de configuração, não otimização de código.
- **2026-12-26 - folga de nível na gravação em AM/SSB/CW**, X55: o AGC mira 1,0 e o gravador captura antes do volume, então AM saturava 28% das amostras (MP3, 7,350 MHz). Com -12 dB só na captura (`capture_gain_db`): 28 amostras em 66 s (0,0009%), RMS -15,3 dBFS. SSB/CW não foram gravados para confirmar. No mesmo dia o X55 reiniciou 30 s após iniciar uma gravação; não se repetiu em 5 min de gravação com coletor de logs, causa desconhecida.

## 2026-12-27: Lote 1 da auditoria no RG35XX H (branch audit-lote1, 708ee9a)

- WFM estéreo + RDS, 182 s: 30 fps, CPU 90,6%, 0 falhas de áudio, RSS 307 MB, 51,3 °C.
- RTL-01/DSP-04: 101 Start e 100 Stop pelo menu (script de botões), sem travar, sem "IQ buffer overflow", sem processo residual. Latência não medida (log em segundos).
- REC-02: pré-gravação de 30 s, partes de 1 MB, saída 0,8 s depois de gravar: 6 partes, 30,73 s, 0 descartes. Divisão com Stop comum: 11 partes, 59,99 s.
- Não testado: REC-01 (a saída do aparelho só oferece uma taxa), saturação forçada da fila IQ, retirada do dongle, botões físicos, outros aparelhos.

## 2026-12-27: Lote 2 da auditoria no RG35XX H (branch audit-lote2, c858b7b)

- WFM, 182 s, mesma configuração e mesmo dongle (FC0013): 30 fps, CPU 90,7% (master 91,0%), 0 falhas de áudio, RSS 339 MB (master 344), 52,1 °C. Comparar só com `lote1-wfm-fc0013`: a RSS muda com a configuração e o `lote1-wfm` de 307 MB não se repetiu.
- DSP-06: o scanner decide só em linhas de espectro sem suavização capturadas após a ressintonia (3 linhas, ~0,3 s a 10 FFT/s por janela). Seek por script ressintonizou no aparelho.
- RTL-02: 21 Start e 20 Stop pelo menu, sem erro, sem travar, sem processo residual.
- DSP-05: a FFT passou a descartar blocos quando ocupada em vez de segurar a recepção (`getDroppedFFTBlocks`).
- Não testado no aparelho: dongle ausente, ocupado ou retirado; ajuste de ganho entre dois tuners; RadioText com emissoras no mesmo canal; modo RAW; Sweep e Scan; outros aparelhos; áudio de ouvido.

## 2026-12-27: duas falhas de gravação do Lote 1 (branch audit-lote1-fix, 34c9f5b)

- Bloco pendente na entrada da de-ênfase saía com a taxa nova: o bloco agora leva a própria taxa e é filtrado com o coeficiente dela.
- Taxa que voltava entre duas partes descartava a cauda do anel (39.808 de 49.024 frames): a cauda é escrita antes do que chegou depois.
- Testes em `ports/x55/test_recording.cpp` falham na revisão 3c739d8 e passam com a correção. Suíte ARM64, TSan e build do RG35XX H ok.
- Pendente: troca de taxa pelo menu em aparelho com duas saídas de taxas distintas.
- Visto na revisão, anterior a esta mudança e não corrigido: sem marca de taxa, a cauda pendente se perde se o stream mudar de taxa (`recording_ui.cpp`); bloco não lido em `deemp.out` reaparece ao religar a de-ênfase (`chain.h`).

## 2026-12-27: duas correções no branch ajuste/scanner-handheld

- Scanner com os 8.192 bins brutos contava ruído como estação (cerca de um terço dos canais na simulação). Passa a detectar no máximo por grupo (~1.024 pontos) e, em passos estreitos, ajusta a frequência nos bins brutos. X55, varredura de ondas curtas com antena de loop: de 206 para 10 resultados (não conferidos de ouvido).
- Descartado: reiniciar a leitura USB a cada ressintonia (37 falhas de áudio/min no RG35XX H, contra 0 na master). A leitura segue e os 19 blocos seguintes saem marcados como desconhecidos; os filtros não são mais zerados a cada marca. Depois: 0 falhas/min no RG35XX H e no X55.
- WFM parado no RG35XX H: 30 fps, CPU 88,9%, 0 falhas, RSS 338 MB.
- Seek e Scan contínuo com perfil de várias bandas ficavam na primeira; agora percorrem todas, e um Seek sem resultado devolve a recepção anterior (modo, largura, de-ênfase, estéreo, amostragem direta e frequência). Conferido no X55 com limiar alto: passou pelas bandas de 3,2 a 26,6 MHz e voltou à origem.
- Uma frequência recusada pelo RTL-SDR com a recepção ligada não a para mais: o tuner volta à última boa, há um aviso na tela, e o scanner desiste após 3 s sem espectro da sintonia pedida. Testado com tuner simulado, não no aparelho. A tela continua mostrando a frequência recusada (como na master).

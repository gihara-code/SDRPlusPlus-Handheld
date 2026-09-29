# SDR++ R35S / R36S test profile — Handheld UI experimental 0.8

Perfil do porte SDR++ 1.1.0 para aparelhos RK3326 ARM64 com tela compacta,
ROCKNIX e PortMaster. Foi testado fisicamente no R35S. **O R36S não foi
testado e aparece aqui apenas como teste solicitado**; clones podem ter
telas, controles e device trees diferentes. Usa o mesmo executável do porte
X55 (`ports/x55/`), com configuração própria para uma tela menor e um
processador mais lento. Base: commit
`052167962dbf9adc2a02825f2f428e7613255d50`.

Inclui RTL-SDR USB, Radio (AM/FM/SSB etc.), saída de áudio RtAudio/ALSA,
bandas, memórias, scanner e a interface Handheld para uso só com os controles.
Nesta versão **não há interface desktop**. R3 alterna o mouse virtual; fora
dele, o analógico direito controla sintonia fina e zoom, e R1/R2 fazem seek.
O launcher usa o runtime Westonpack do PortMaster.

## Instalar no cartão

1. Extraia `sdrpp-r36s.zip` na pasta `ports` do cartão usado pelo ROCKNIX.
   Devem aparecer `ports/SDR++ R35S-R36S.sh` e `ports/sdrpp-r36s/`.
2. Use uma instalação atualizada do PortMaster. Na primeira execução, a rede
   pode ser necessária para baixar `weston_pkg_0.2.squashfs`.
3. Conecte o RTL-SDR na porta USB OTG (com adaptador USB-C/micro-USB para
   USB-A) e abra **SDR++ R35S-R36S** no menu Ports. O dongle é alimentado
   pela bateria do aparelho.
4. O receptor inicia automaticamente. Para FM comercial, use Menu → Bands →
   FM Broadcast.

As configurações ficam em `sdrpp-r36s/conf/` e devem ser preservadas nas
atualizações. `config.default.json` e `rtl_sdr_config.default.json` só são
copiados na primeira execução.

A resolução vem do PortMaster (`DISPLAY_WIDTH`/`DISPLAY_HEIGHT`) e, na falta
dela, do framebuffer; o padrão é 640×480. O `log.txt` registra o valor usado
pelo launcher e o tamanho que a interface recebeu:

```text
SDR++ R3xS: display 640x480 (PortMaster)
Handheld display: 640x480, framebuffer scale 1.00, compact layout, scale 0.80
```

## Controles

| Controle | Ação |
|---|---|
| ◀ ▶ | Sintonizar (segurando, repete); nos menus, mudar o valor |
| ▲ ▼ | Passo maior/menor na tela principal; navegar nos menus |
| L1 / L2 | Memória anterior / próxima, na lista escolhida em Memories |
| R1 / R2 | Seek: próxima estação acima / abaixo |
| Select | Mute (ao soltar) |
| Select + ▲ / ▼ | Zoom do espectro: aproxima / afasta (segurando, continua) |
| A | Menu rápido de rádio; nos menus, confirmar |
| B | Voltar; na tela principal, parar o scanner |
| B + ▲ / ▼ | Seek (atalho alternativo) |
| X | Próxima largura de filtro; no painel Scanner: salvar a frequência |
| Y | Abrir Memories; em Memories, salvar a estação atual |
| Start | Menu principal; segurar 1 s: espectro em tela cheia (de novo para voltar) |
| Volume | Botões de volume do aparelho (o do SDR++ fica em Menu → Audio) |
| Atalho de saída do PortMaster | Encerrar (normalmente Select + Start) |

Os analógicos são atalhos: tudo o que fazem também existe nos botões acima.

| Analógico | Ação |
|---|---|
| Esquerdo ◀ ▶ | Sintonia contínua com aceleração |
| Esquerdo ▲ ▼ | Rolar listas nos menus |
| Direito ◀ ▶ | Sintonia fina, em décimos do passo |
| Direito ▲ ▼ | Zoom contínuo do espectro |
| R3 (clique do direito) | Liga/desliga o mouse virtual |

**Mouse virtual:** R3 liga o cursor (indicador `MOUSE` na barra superior).
O analógico direito move o cursor, A clica e segurar A arrasta: clicar no
waterfall sintoniza aquele ponto; nos menus, escolhe a linha. R3 de novo, B,
o direcional ou 5 s sem uso desligam o mouse. R1/R2 continuam fazendo seek.
As dicas dos analógicos e as opções Stick deadzone e Tune sensitivity só
aparecem quando o controle tem analógicos.

O SDR++ lê o controle diretamente. O `sdrpp.gptk` padrão só espelha os
botões como teclas de mesmo significado (L1/L2 = F7/F8, R1/R2 = F5/F6,
R3 = F12) e fornece o atalho de saída. O launcher copia o mapeamento SDL que o PortMaster gerou
para `conf/gamecontrollerdb.txt`. No R35S o GLFW não lista o controle
(`r33s_joypad`, que o ROCKNIX identifica como R33S) sob o Westonpack; nesse
caso o SDR++ registra cada `/dev/input/event*` no log e lê o controle direto
de lá, com o mesmo mapeamento:

```text
Handheld input: evdev /dev/input/event3 "r33s_joypad" GUID <guid>, <n> buttons, <n> axes, <n> hats, open ok
Handheld input: reading /dev/input/event3 directly, gamepad: yes (evdev), SDL mapping: <linha>
```

Se o controle não for reconhecido (`gamepad: NO MAPPING`, ou `native gamepad
not detected` e um aviso na tela), crie `sdrpp-r36s/controls.cfg` com:

```bash
GPTK_PROFILE=fallback
```

O launcher passa a usar `sdrpp-fallback.gptk`, que envia teclas para todas as
ações; o analógico esquerdo vira direcional. Sintonia fina, zoom pelo
analógico e o mouse virtual exigem o controle nativo.

## Tela

O layout compacto é usado em telas com menos de 960 px de largura. Os textos
seguem uma referência de 800×600 (escala 80% a 640×480), para continuarem
legíveis numa tela de 3,5". **Settings → UI scale** (75–150%) ajusta tudo
junto.

- **Tela principal:** barra superior (modo, RX, scanner, mouse, SNR e
  volume), frequência grande, em FM o nome da estação e o radiotexto do RDS,
  linha de informações (filtro, passo, banda, estéreo), espectro e waterfall,
  barra de dicas.
- **Menus:** ocupam a tela inteira abaixo da barra superior, que passa a
  mostrar a frequência e o nome RDS ao lado do modo e do SNR. O espectro volta ao fechar o
  menu. Nada é desenhado sob o menu, o que também poupa processamento.
- **Espectro em tela cheia:** segure Start. A sintonia, o seek e o zoom
  continuam funcionando; Start curto abre o menu.

**Source → Device** escolhe entre vários dongles e **Audio → Output**, a saída
de som. Em FM, **Radio → RDS** mostra o nome da estação (depois de chegar
inteiro, alguns segundos após sintonizar) e as memórias salvas recebem esse
nome. Em **Settings → Menu detail**, Basic mantém só os controles essenciais;
Advanced libera squelch, em Display o tamanho da FFT e a faixa de níveis e,
em **Source**, as opções do RTL-SDR:

| Opção | Observação |
|---|---|
| Sample rate | Ao escolher, o receptor reinicia sozinho após soltar o direcional |
| Tuner AGC / RF gain | Ganho automático ou manual |
| PPM correction | Correção de frequência do cristal, −200 a +200 |
| Bias-T (antenna power) | Pede confirmação antes de ligar: coloca 4,5 V na entrada da antena |
| HF input | Também no Basic: `DIRECT Q` para HF em dongles genéricos |

## Desempenho

O RK3326 tem quatro núcleos Cortex-A35 e 1 GB de RAM, bem menos que o
RK3566 do X55. Os padrões deste porte são:

| Ajuste | R35S/R36S | X55 |
|---|---|---|
| FM | mono | estéreo |
| Taxa do RTL-SDR (dongles novos) | 1,024 MS/s | 2,4 MS/s |
| FFT | 2048 pontos, 10/s | 8192 pontos, 15/s |
| Quadros por segundo da interface | até 30 | vsync |
| Áudio | período de 40 ms e fila de 200 ms | período de 50 ms e fila de 150 ms |

**FM em mono:** no R35S a decodificação estéreo não roda em tempo real e o
áudio fica com cliques; sem ela o som é contínuo. Testes no aparelho: com
estéreo, nem desligar o waterfall nem baixar a taxa para 250 kS/s resolveram.
**Menu → Radio → Stereo** ainda liga o estéreo, e a escolha passa
a valer também ao aplicar a banda FM.

1,024 MS/s mostra cerca de 1 MHz de espectro por vez; o scanner se adapta à
janela menor. A cada minuto o `log.txt` registra a carga:

```text
Handheld load: <quadros> fps, CPU <n>% of one core, 1.024 MS/s, receiving
```

A fila de áudio fica entre o processamento e a placa de som: o som só começa
com a fila cheia, e um bloco atrasado é coberto por ela em vez de virar um
clique. Se a fila secar, o log mostra, no máximo uma vez por minuto:

```text
Audio FIFO: <n> underruns, <n> overflows in the last minute, <n> ms queued
```

Se ainda houver cortes, aumente `SDRPP_AUDIO_FIFO_MS` (20 a 1000 ms) em
`run-app.sh` ou reduza a taxa. Se sobrar CPU, 1,536 ou
2,048 MS/s mostram mais espectro.

## Bandas e scanner

Iguais aos do X55. **Menu → Bands** aplica modo, filtro, passo, grade de
canais, de-ênfase, estéreo e AGC da faixa (UIT Região 2: FM 76–108 MHz, AM,
ondas curtas, radioamador SSB/CW/FM, Airband, Marine VHF, PX). Faixas abaixo
de 30 MHz funcionam direto no RTL-SDR Blog V4; dongles genéricos precisam de
**Source → HF input → DIRECT Q**.

O scanner roda em segundo plano e aparece na barra superior. **Seek** (R1/R2)
vai à próxima estação; **Scan** percorre a banda parando nas estações;
**Sweep to memories** grava as estações encontradas na lista `Scan <banda>`
de Memories. B ou a sintonia manual param o scanner. Detalhes em
`ports/x55/README.md` no código-fonte.

## Estado da validação

`smoke-result.json` no pacote registra a verificação feita no build: o
executável ARM64 em Xvfb/llvmpipe a 640×480, sem receptor e sem hardware de
áudio. Confere a interface Handheld em layout compacto, que `--desktop` é
ignorado, o limite de 30 quadros/s, os quatro módulos e a ausência de crash
sem dispositivo de áudio.

**Primeiro teste no R35S:** a interface abriu pelo Westonpack/GL4ES a
640×480 e a recepção FM funcionou. Os cliques vinham da decodificação
estéreo: em mono o áudio ficou perfeito. Os botões são lidos direto de
`/dev/input`; os analógicos não aparecem porque o ROCKNIX identifica o
aparelho como R33S (`DEVICE_NAME=R33S`, `r33s_joypad` com 0 eixos), cujo
device tree não tem analógicos. Escolha no ROCKNIX o device tree do R35S.
O R36S não foi testado; há muitos clones com telas e controles diferentes.

O runtime `weston_pkg_0.2.squashfs` precisa estar em
`ports/PortMaster/libs/`. Sem internet no aparelho, copie-o de outro cartão
(é o mesmo do X55) ou baixe-o no computador.

Se voltar ao menu, consulte `sdrpp-r36s/log.txt`. O modo gráfico padrão é
`headless noop kiosk crusty_glx_gl4es`. Para investigar outro caminho, crie
`sdrpp-r36s/graphics.cfg`, por exemplo:

```bash
WESTON_MODE="drm gl kiosk system"
```

## Recompilar no WSL

Na raiz do código-fonte:

```bash
bash ports/r36s/build.sh
```

O script compila com `ports/x55/build.sh compile` (mesmo executável, saída em
`build-x55/cmake/`) e empacota em `build-r36s/`: `package/`, logs,
`smoke-result.json`, `dist/sdrpp-r36s.zip` e
`dist/sdrpp-r36s-source.tar.gz`. `bash ports/r36s/build.sh screenshots`
grava `build-r36s/screenshots/<tela>-<escala>.png` a 640×480, a 100% e 125%,
incluindo `biast` (confirmação do bias-T) e `spectrum` (tela cheia).

## Alterações da 0.8 (em desenvolvimento)

- Interface e controles iguais aos do X55 (que perdeu o modo desktop):
  L1/L2 memórias, Select + ▲▼ zoom, Select mute ao soltar, volume pelos
  botões do aparelho (SDR++ a 100%), R3 liga o mouse virtual.
- RDS no FM (nome e radiotexto), Source → Device, Audio → Output, FFT e
  faixa de níveis em Display (Advanced).
- `--handheld-only` passado pelo launcher em vez de `handheldOnly` no
  `config.json`.
- A medir no R35S: o custo do RDS (roda mesmo em mono). Se voltarem os
  cliques, desligue em Menu → Radio → RDS e informe o `log.txt`.

## Alterações da 0.7

- Porte R35S/R36S: launcher com resolução detectada, cursor oculto e padrões
  mais leves (1,024 MS/s, FFT 2048 a 10/s, 30 quadros/s).
- Fila de áudio contra cliques (primeiro teste no R35S: interrupções com a
  CPU em 197% de um núcleo) e FM em mono por padrão (`handheldFmStereo`).
- Leitura do controle direto de `/dev/input` quando o GLFW não o lista
  (primeiro teste no R35S: analógicos sem efeito), com diagnóstico no log.
- `handheldOnly`: sem interface desktop nem mouse virtual; R1/R2 fazem seek,
  analógico direito faz sintonia fina e zoom, Start longo mostra só o
  espectro.
- Layout compacto para telas estreitas, com menus em tela cheia e a
  frequência na barra superior; mensagens longas se ajustam à largura.
- Source (Advanced): PPM e bias-T com confirmação; a troca de sample rate
  reinicia o receptor sozinha.
- `maxFrameRate` limita os quadros por segundo; o log registra a resolução,
  o layout e a carga a cada minuto.

SDR++ é GPL-3.0; veja `licenses/` no pacote e `license` no código-fonte.

Referências: [SDR++](https://github.com/AlexandreRouma/SDRPlusPlus),
[Westonpack](https://github.com/binarycounter/Westonpack/wiki),
[gptokeyb](https://portmaster.games/gptokeyb-documentation.html).

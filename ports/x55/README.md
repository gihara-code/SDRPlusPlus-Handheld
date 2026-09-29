# SDR++ X55 — Handheld UI experimental 0.8

Porte do SDR++ 1.1.0 para Powkiddy X55 (ARM64, 1280×720), ROCKNIX e
PortMaster. Base: commit `052167962dbf9adc2a02825f2f428e7613255d50`.

Inclui RTL-SDR USB, Radio (AM/FM/SSB etc.) com RDS, saída de áudio
RtAudio/ALSA, bandas, memórias, scanner e uma interface própria para uso só
com os controles, a mesma do porte R35S/R36S. A interface desktop original
do SDR++ não faz parte do pacote desde a 0.8.
O launcher usa o runtime Westonpack do PortMaster.

## Instalar no cartão

1. Extraia `sdrpp-x55.zip` na pasta `ports` do cartão usado pelo ROCKNIX.
   Devem aparecer `ports/SDR++ X55.sh` e `ports/sdrpp-x55/`.
2. Use uma instalação atualizada do PortMaster. Na primeira execução, a rede
   pode ser necessária para baixar `weston_pkg_0.2.squashfs`.
3. Conecte o RTL-SDR na porta USB host/OTG e abra **SDR++ X55** no menu Ports.
4. O receptor inicia automaticamente. Com vários dongles, escolha em
   Menu → Source → Device; para FM comercial, use Menu → Bands → FM Broadcast.

O pacote usa a pasta `sdrpp-x55`, separada de instalações chamadas `sdrpp`.
As configurações são salvas em `sdrpp-x55/conf/`. Atualizações devem preservar
essa pasta. O arquivo `config.default.json` só é copiado na primeira execução.
Os valores iniciais são 1280×720, escala 100%, FFT de 8192 pontos e 15 atualizações/s.

## Controles

A partir da 0.8 todos os aparelhos usam a mesma interface Handheld e os
mesmos controles; não há mais interface desktop nos pacotes.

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

### Bandas

**Menu → Bands** aplica de uma vez modo, filtro, passo, grade de canais,
de-ênfase, estéreo e AGC otimizados para a faixa, e volta à última frequência
ouvida nela. Grupos com várias faixas escolhem com ◀ ▶ e aplicam com A.
Frequências conforme o Brasil (UIT Região 2):

| Banda | Faixa | Modo | Filtro | Passo |
|---|---|---|---|---|
| FM Broadcast (inclui FM estendido) | 76–108 MHz | WFM estéreo, 75 µs | 200 kHz | 200 kHz em décimos ímpares (88,1…) |
| AM (MW) | 530–1700 kHz | AM | 10 kHz | 10 kHz |
| Shortwave 120 m … 11 m | faixas de radiodifusão | AM | 7 kHz | 5 kHz |
| Ham SSB 160 m … 10 m | faixas de radioamador | LSB abaixo de 10 MHz, USB acima | 2,8 kHz | 100 Hz |
| Ham CW 40 m / 20 m | segmentos de CW | CW | 500 Hz | 50 Hz |
| Airband | 118–137 MHz | AM | 8 kHz | 25 kHz (8,33 kHz no passo) |
| Marine VHF | 156–162 MHz | NFM | 12,5 kHz | 25 kHz (canal 16) |
| Ham 2 m / 70 cm | 144–148 / 430–440 MHz | NFM | 12,5 kHz | 5 / 12,5 kHz |
| PX (CB) | 26,965–27,405 MHz | AM | 8 kHz | 10 kHz (26,965, 26,975…) |

Faixas abaixo de 30 MHz (AM, ondas curtas, SSB, CW, PX) funcionam direto no
RTL-SDR Blog V4. Dongles genéricos precisam de *direct sampling*: em
**Source → HF input**, escolha `DIRECT Q`; ele é ligado só nas bandas de HF e
desligado nas demais. Mudanças manuais depois de escolher a banda são
mantidas; a banda continua valendo como faixa de frequências. Na primeira
execução de uma instalação nova, a banda salva (FM) é aplicada uma vez, para
já começar com de-ênfase de 75 µs e estéreo.

### Scanner

O scanner roda em segundo plano, com qualquer tela aberta, e aparece na barra
superior (`SEEK`, `SCAN`, `HOLD`, `PAUSE` ou `SWEEP 45%`). Ele lê a FFT do
waterfall: examina de uma vez todos os canais visíveis e só ressintoniza
quando a janela acaba, como o módulo scanner do SDR++. Uma estação é um canal
da grade da banda (FM 88,1, 88,3…; PX 26,965…) cujo nível passa o **limiar
acima do ruído** e que é o mais forte entre os vizinhos, de modo que uma
emissora forte não gera cópias nos canais ao lado. O pico DC do RTL-SDR fica
sempre entre dois canais. O áudio fica mudo enquanto o scanner se move.

- **Seek** (R1/R2 ou B + ▲/▼ na tela principal, ou Scanner → Seek up/down): vai à
  próxima estação da banda naquela direção, dando a volta nas pontas; se não
  houver nenhuma, volta à frequência inicial.
- **Scan** (Scanner → Scan): percorre a banda sem parar, fica em cada estação
  enquanto ela transmite e segue após o tempo de *linger* sem sinal. A pausa e
  retoma; ao retomar, sai da estação na hora.
- **Sweep to memories**: visita a banda inteira uma vez e grava as estações
  encontradas na lista `Scan <banda>` de Memories (por exemplo `Scan FM`),
  substituindo o resultado anterior da mesma banda. Uma varredura sem
  estações mantém a lista anterior.

A faixa é a banda sintonizada; fora das bandas valem Start/End/Step/Mode do
painel. B, ◀ ▶ ou o analógico esquerdo param o scanner; seek e sweep
interrompidos voltam à frequência inicial. O receptor precisa estar ligado.
**Threshold** é a margem em dB acima do ruído (padrão 10 dB); **Settle time**
é a espera após cada ressintonia para a FFT se atualizar (padrão 250 ms;
aumente se ele pular estações com a FFT a menos de 15 quadros/s). Em
**Memories**, a linha List mostra todas as listas ou só uma.

### Tela

A tela principal tem de cima para baixo:

- barra superior com modo, estado (RX/STOPPED), scanner, mouse, fonte, SNR e
  volume;
- frequência grande (MHz.kHz em destaque, Hz menores);
- em FM com RDS, o nome da estação e o radiotexto rolando;
- linha de informações com filtro, passo, banda, estéreo e, no Advanced,
  AGC/ganho e squelch;
- espectro e waterfall ocupando o restante;
- barra de dicas com os botões da tela atual.

Os menus abrem como um **painel lateral à direita**, sobre o espectro, sem
esconder a frequência. Em cada linha, ◀ ▶ indicam que o valor muda com o
direcional. Listas longas rolam acompanhando o foco. **Settings → UI scale**
(75–150%) escala todos os textos e medidas juntos.

O menu principal oferece Bands, Radio, Memories, Scanner, Source, Audio,
Display, Settings, Receiver (start/stop) e Exit. Memories são as estações
salvas no Frequency Manager (Y salva; X duas vezes apaga), agrupadas por lista
e em ordem de frequência; em FM com RDS, a memória recebe o nome da estação
(por exemplo `RADIO XYZ 101.7`). O menu Radio traz banda, demodulação, passo,
filtro e, em WFM, estéreo, de-ênfase e RDS.

**Source → Device** escolhe entre vários dongles RTL-SDR conectados (o
receptor reinicia sozinho); **Audio → Output** escolhe a saída de som. Em
**Settings → Menu detail**, Basic mantém só os controles essenciais; Advanced
libera squelch, AGC, ganho RF, sample rate (o receptor reinicia sozinho),
correção PPM e bias-T do RTL-SDR (ligar pede confirmação, porque coloca
4,5 V na entrada da antena), e em Display o tamanho da FFT e a faixa de
níveis (topo e piso, em dB) do espectro e do waterfall.

**RDS:** ligado por padrão no FM (Menu → Radio → RDS). O nome aparece depois
de chegar inteiro, alguns segundos após sintonizar, e só se a emissora
transmite RDS e o sinal é bom. Os acentos do padrão RDS (á, ç, ã…) são
convertidos.

O SDR++ lê o gamepad diretamente, pelo GLFW ou, se o GLFW não o listar,
direto de `/dev/input`. O `sdrpp.gptk` padrão só espelha botões como teclas
de mesmo significado (L1/L2 = F7/F8, R1/R2 = F5/F6, R3 = F12) e fornece o
atalho de saída; os analógicos ficam só com a leitura nativa, para não
sintonizar duas vezes.

O GLFW só trata um joystick como gamepad se tiver um mapeamento para ele, e
não lê os mapeamentos SDL do PortMaster. Por isso o launcher copia o
mapeamento gerado para o aparelho (`SDL_GAMECONTROLLERCONFIG_FILE`) para
`conf/gamecontrollerdb.txt`, e o SDR++ o carrega no GLFW na inicialização,
aceitando os GUIDs com CRC das SDL recentes e, se ainda assim o GUID não
bater, o mapeamento com o mesmo nome do controle. O GLFW 3.3 descarta sem
aviso mapeamentos com os modificadores de saída do SDL (`+leftx:b5`), como o
que o PortMaster gera para o `retrogame_joypad` do X55; nesse caso o próprio
SDR++ aplica o mapeamento aos eixos e botões brutos. O `log.txt` registra o
mapeamento usado, cada joystick encontrado e se há analógicos:

```text
Handheld input: SDL mapping for "retrogame_joypad": <linha do gamecontrollerdb>
Handheld input: joystick 0 "retrogame_joypad" GUID <guid>, 4 axes, 17 buttons, 0 hats, gamepad: yes (SDR++)
Handheld input: analog sticks yes
```

Se o controle não for reconhecido (`gamepad: NO MAPPING`, ou `native gamepad
not detected` e um aviso na tela), crie `sdrpp-x55/controls.cfg` com:

```bash
GPTK_PROFILE=fallback
```

O launcher passa a usar `sdrpp-fallback.gptk`, que envia teclas para todas
as ações; o analógico esquerdo vira direcional. Sintonia fina, zoom pelo
analógico e o mouse virtual exigem o controle nativo.

## Estado da validação

`smoke-result.json` no pacote registra a verificação executada durante o build.
Ela usa o executável ARM64, Xvfb e llvmpipe a 1280×720, sem receptor e sem
hardware de áudio. Confere a interface Handheld (e que `--desktop` não a
deixa), a detecção de analógicos, os quatro módulos e a ausência de crash
quando nenhum dispositivo de áudio está disponível.

**Validado no X55 real:** a base 0.4 (PortMaster, Westonpack/GL4ES, áudio,
RTL-SDR genéricos e Blog V4) e a 0.6 (mouse virtual pelos analógicos,
recepção), preservadas em `backups/x55/`. **Ainda a testar (0.8):** os novos
controles (L1/L2 memórias, Select + ▲▼ zoom, R3 mouse), RDS, Source → Device,
Audio → Output e a ausência da interface desktop.

O pacote usa librtlsdr 2.0.3, com suporte ao RTL-SDR Blog V4 e liberação
automática do driver DVB quando possível. O driver anterior, librtlsdr 0.6.0,
funcionava com dongles genéricos, mas não com o V4 testado.

O launcher configura períodos de áudio de 50 ms e quatro buffers. O callback
não bloqueia a thread ALSA: ele toca de uma fila de 150 ms que o DSP
alimenta, e só entrega silêncio se a fila secar, evitando uma cascata de
underruns. Isso acrescenta alguma latência, mas não altera a recepção. Para testar outro valor, defina
`SDRPP_AUDIO_BUFFER_MS` antes de iniciar; são aceitos valores de 10 a 250 ms.
Se ainda houver cortes, reduza a taxa do RTL-SDR para 1,024 ou 1,536 MS/s e a
FFT para 4096 pontos.
O pacote usa bibliotecas do firmware para glibc, libstdc++, ALSA e a pilha gráfica.
Veja `build-info.json` para as versões compiladas e os símbolos glibc exigidos.

Se voltar ao menu, consulte `sdrpp-x55/log.txt`. Se a interface abrir sem som,
verifique o dispositivo em Menu → Audio → Output. Se o receptor não aparecer, confira
USB, alimentação e eventual ocupação pelo driver DVB do firmware.

O modo gráfico padrão é `headless noop kiosk crusty_glx_gl4es`. Westonpack
trata ROCKNIX/Panfrost especialmente. Para investigar outro caminho, crie
`sdrpp-x55/graphics.cfg`, por exemplo:

```bash
WESTON_MODE="drm gl kiosk system"
```

Esse ajuste é experimental e depende do driver selecionado no aparelho.

## Recompilar no WSL

Na raiz do código-fonte:

```bash
bash ports/x55/build.sh
```

O script usa a imagem ARM64 local identificada em `build.sh`, executa sem rede
e monta o código em somente leitura. É necessário Docker e suporte a execução
ARM64 por emulação. A imagem foi gerada pelo `Dockerfile` deste porte com
librtlsdr 2.0.3 e RtAudio 6.0.1; o build não faz checkout nem atualiza a base
do SDR++.

Saídas em `build-x55/`: `cmake/`, `package/`, logs, `dependencies.txt`,
`smoke-result.json` e `dist/sdrpp-x55.zip`. O arquivo
`dist/sdrpp-x55-source.tar.gz` contém o código correspondente e os scripts.

Depois de empacotar, `bash ports/x55/build.sh screenshots` abre o binário
ARM64 no Xvfb uma vez por tela da Handheld UI, a 100% e 150%, com uma
estação RDS simulada, e grava `build-x55/screenshots/<tela>-<escala>.png`. A
variável `SDRPP_HANDHELD_SCREEN` (`menu`, `bands`, `radio`, `memories`,
`scanner`, `source`, `audio`, `display`, `settings`, `exit`, `quick`, `biast`,
`devices`, `audiodevices`, `spectrum`, `mouse`) abre uma tela direto na
inicialização, e `SDRPP_HANDHELD_FAKE_RDS="NOME|texto"` simula o RDS; servem
também para depuração.

Para usar outra imagem compatível, defina `SDRPP_BUILDER_IMAGE`. Uma receita
para reconstruir o ambiente está em `ports/x55/Dockerfile`:

```bash
docker build --platform=linux/arm64 -t sdrpp-x55-builder -f ports/x55/Dockerfile .
SDRPP_BUILDER_IMAGE=sdrpp-x55-builder bash ports/x55/build.sh
```

Essa reconstrução baixa dependências e pode produzir versões diferentes das
da imagem local original. O build registra o ID efetivamente usado.

## Alterações no código

- Compatibilidade com RtAudio 6, mantendo o caminho da API anterior.
- librtlsdr 2.0.3 com suporte ao RTL-SDR Blog V4.
- Callback ALSA não bloqueante e perfil de buffer mais estável no X55.
- Handheld UI nativa, ativada por `--handheld` ou `handheldUI=true`.
- Abstração de gamepad, menus focáveis, tuning analógico, scanner e presets.
- Mouse virtual híbrido no analógico direito, com clique, arraste, roda,
  cursor de alto contraste e troca automática entre gamepad/mouse físico.
- Tratamento de lista vazia e de falha ao abrir/iniciar a saída de áudio.
- Encerramento com erro quando GLFW não consegue criar uma janela/contexto.
- Loader OpenGL do ImGui compatível com GL4ES preloaded e contextos OpenGL 2.1.
- Scripts de build, pacote, controles e configuração específicos do X55.

### 0.6 (estável, tag `x55-stable-0.6`)

- Cliques do mouse virtual em R2/R1, volume em L1/L2, Start longo alterna a
  interface; gamepad e mouse virtual também na interface desktop.
- Perfil gptokeyb mínimo por padrão e `sdrpp-fallback.gptk` opcional.
- Mapeamento SDL do PortMaster carregado no GLFW (GUIDs com CRC, busca pelo
  nome do controle); quando o GLFW 3.3 o rejeita, o SDR++ aplica o mapeamento
  sozinho (modificadores de saída, meio eixo, hats). Diagnóstico de cada
  joystick no `log.txt`.
- Arrastar o waterfall no modo Handheld agora sintoniza o receptor.
- Scanner: retomada não prende mais na mesma estação; início/fim sempre
  válidos; passo pela tabela de passos; modo padrão WFM.
- O perfil de rádio não é mais reaplicado a cada inicialização (ganho
  manual e filtro são preservados).
- Frequency Manager: lista criada pela Handheld aparece de imediato no
  desktop; entradas incompletas não derrubam o programa.
- Novo layout 1280×720: barra superior, frequência grande, linha de
  informações, espectro/waterfall e barra de dicas; menus declarativos em
  painel lateral com rolagem pelo foco; uma única escala para textos e
  medidas; fontes em dois tamanhos para a escala de 150%.
- Presets lidos do Frequency Manager só ao abrir a lista e após mudanças.
- Bands: 30 faixas para o Brasil com ajustes otimizados; Presets passam a
  se chamar Memories, com confirmação para apagar; de-ênfase, estéreo e
  direct sampling expostos pelas interfaces dos módulos.
- Scanner em segundo plano por FFT: seek ▲▼, scan com linger e varredura da
  banda para Memories; limiar relativo ao ruído, grade de canais da banda,
  áudio mudo em movimento; testes unitários com receptor simulado
  (`test_scanner.cpp`). A banda salva é aplicada na primeira execução.

### 0.8 (em desenvolvimento): interface única

- Sem interface desktop: o launcher passa `--handheld-only`, como no
  R35S/R36S. Mesmos menus (Basic/Advanced) e controles em todos os aparelhos.
- L1/L2 percorrem as memórias; o volume fica com os botões do aparelho e o
  do SDR++ passa a 100% (uma vez, em instalações anteriores).
- Select + ▲/▼ faz zoom do espectro; Select sozinho é mute ao soltar.
- R3 liga o mouse virtual sob demanda (A clica); analógicos são atalhos
  opcionais, e suas dicas só aparecem quando o controle os tem.
- RDS no FM: nome da estação e radiotexto na tela, opção no menu Radio,
  memórias com o nome da estação; acentos do padrão RDS convertidos.
- Source → Device (vários dongles), Audio → Output e, em Display
  (Advanced), tamanho da FFT e faixa de níveis: o que antes exigia o desktop.
- Correção: o dongle salvo agora é o aberto ao reiniciar (antes o primeiro
  da lista podia ser usado).
- gptokeyb: L1/L2 = F7/F8, R1/R2 = F5/F6, R3 = F12 (antes R1/R2 enviavam F11,
  a tecla de tela cheia).

### 0.7 (código compartilhado com o R35S/R36S, tag `r36s-0.7`)

- O porte R35S/R36S (`ports/r36s/`) usa este mesmo executável; veja o README
  dele.
- Source (Advanced): correção PPM e bias-T com confirmação; trocar o sample
  rate reinicia o receptor sozinho em vez de pedir para pará-lo.
- `log.txt` registra a resolução e o layout da interface e, a cada minuto,
  quadros por segundo e uso de CPU (`Handheld load`).
- O código-fonte empacotado não inclui mais `backups/` nem pastas `build-*`.
- Menu Radio → Stereo passa a valer também ao aplicar a banda FM
  (`handheldFmStereo`); antes a banda sempre religava o estéreo.
- Fila de áudio de 150 ms (`SDRPP_AUDIO_FIFO_MS`) entre o processamento e o
  callback não bloqueante: um bloco atrasado deixa de virar silêncio.
- Se o GLFW não listar o controle, o SDR++ o lê direto de `/dev/input` com o
  mapeamento do PortMaster e registra os dispositivos no log.

SDR++ é GPL-3.0; veja `licenses/` no pacote e `license` no código-fonte.

Referências: [SDR++](https://github.com/AlexandreRouma/SDRPlusPlus),
[Westonpack](https://github.com/binarycounter/Westonpack/wiki),
[gptokeyb](https://portmaster.games/gptokeyb-documentation.html).

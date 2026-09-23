# SDR++ X55 — Handheld UI experimental 0.6

Porte inicial do SDR++ 1.1.0 para Powkiddy X55 (ARM64, 1280×720), ROCKNIX
e PortMaster. Base: commit `052167962dbf9adc2a02825f2f428e7613255d50`.

Inclui RTL-SDR USB, Radio (AM/FM/SSB etc.), saída de áudio RtAudio/ALSA,
presets, scanner e uma interface ImGui própria para uso por gamepad. A UI
desktop original continua disponível com `--desktop`.
O launcher usa o runtime Westonpack do PortMaster.

## Instalar no cartão

1. Extraia `sdrpp-x55.zip` na pasta `ports` do cartão usado pelo ROCKNIX.
   Devem aparecer `ports/SDR++ X55.sh` e `ports/sdrpp-x55/`.
2. Use uma instalação atualizada do PortMaster. Na primeira execução, a rede
   pode ser necessária para baixar `weston_pkg_0.2.squashfs`.
3. Conecte o RTL-SDR na porta USB host/OTG e abra **SDR++ X55** no menu Ports.
4. O receptor inicia automaticamente. Abra **Source** no menu caso queira trocar
   o dispositivo; para FM comercial, selecione WFM no menu rápido.

O pacote usa a pasta `sdrpp-x55`, separada de instalações chamadas `sdrpp`.
As configurações são salvas em `sdrpp-x55/conf/`. Atualizações devem preservar
essa pasta. O arquivo `config.default.json` só é copiado na primeira execução.
Os valores iniciais são 1280×720, escala 100%, FFT de 8192 pontos e 15 atualizações/s.

## Controles da Handheld UI

A interface usada é a salva em `conf/config.json` (`handheldUI`, ativada na
primeira execução). Para alternar entre Handheld e desktop:

- **segure Start por 1 segundo**, em qualquer uma das duas interfaces;
- ou, na Handheld, **Settings → Desktop UI**; no desktop, **Display →
  Switch to Handheld UI**.

A escolha é salva e vale na próxima inicialização. Ao atualizar de uma versão
anterior, a primeira execução da 0.6 abre na Handheld uma única vez (até a 0.5
o launcher forçava essa interface). Em uma instalação comum,
`sdrpp --handheld` ou `sdrpp --desktop` forçam uma interface só naquela sessão.

| Controle | Ação |
|---|---|
| Direcional esquerda/direita | Sintonizar ou alterar valor |
| Direcional cima/baixo | Passo maior/menor na tela principal; navegar nos menus |
| Analógico esquerdo X | Sintonização contínua com aceleração |
| Analógico esquerdo Y | Rolar menus quando o mouse virtual estiver ativo |
| Analógico direito | Mover o cursor virtual; ativa automaticamente o modo mouse |
| R2 | Clique esquerdo do mouse virtual (segurar = arrastar) |
| R1 | Clique direito do mouse virtual |
| A | Abrir/confirmar pelo foco; volta ao modo foco se o cursor estiver ativo |
| B | Voltar |
| X | Próxima largura de filtro; durante scanner: salvar frequência |
| Y | Abrir presets; em Presets, salvar estação atual |
| L1 / L2 | Aumentar/diminuir volume |
| Select | Mute |
| Start | Menu principal; segurar 1 s alterna Handheld/desktop |
| Atalho de saída do PortMaster | Encerrar (normalmente Select + Start) |

Os cliques em R2/R1 só acontecem com o cursor visível: se ele estiver
oculto, o primeiro toque apenas o mostra, e o clique vem no toque seguinte.
Mouse virtual, volume, mute e o atalho de Start também funcionam na
interface desktop; lá o direcional não oculta o cursor.

### Tela

A tela principal, pensada para 1280×720, tem de cima para baixo:

- barra superior com modo, estado (RX/STOPPED), scanner, fonte, SNR e volume;
- frequência grande (MHz.kHz em destaque, Hz menores);
- linha de informações com filtro, passo, perfil e, no modo Advanced, AGC/ganho
  e squelch;
- espectro e waterfall ocupando o restante (cerca de 60% da altura);
- barra de dicas com os botões da tela atual.

Os menus abrem como um **painel lateral à direita**, sobre o espectro, sem
esconder a frequência. Em cada linha, ◀ ▶ indicam que o valor muda com o
direcional; com o mouse, clicar nas setas diminui/aumenta. Listas longas
rolam acompanhando o foco. **Settings → UI scale** (75–150%) escala todos os
textos e medidas juntos; o texto mínimo é de 24 px a 100%.

O menu principal oferece Radio, Presets, Scanner, Source, Audio, Display,
Settings, Receiver (start/stop), Desktop UI e Exit. Presets usam o Frequency
Manager real. O scanner varre enquanto o painel Scanner está aberto, sem
bloquear áudio ou renderização, e segura quando o SNR ultrapassa o limite
configurado. As preferências são persistidas em `conf/config.json`.
O menu Radio inclui perfis FM Broadcast, AM Broadcast, Airband, NFM, SSB e CW.
Em **Settings → Menu detail**, Basic mantém só os controles essenciais;
Advanced libera squelch, AGC, ganho RF e sample rate do RTL-SDR.

A entrada alterna automaticamente entre três modos. O direcional e os botões
de navegação restauram o foco lógico de gamepad; o analógico direito ativa o
mouse virtual; mover um mouse físico entrega novamente o cursor ao mouse real.
O cursor virtual funciona também diretamente sobre spectrum e waterfall. Ele
some após três segundos parado por padrão, reaparecendo ao mover ou clicar.
Em **Settings** é possível ligar/desligar o mouse virtual e ajustar
sensibilidade, deadzone, aceleração, tamanho do cursor e ocultação automática.
Essas opções também são persistidas em `conf/config.json`.

O caminho principal lê o gamepad diretamente pelo GLFW. O `sdrpp.gptk`
padrão só espelha botões como teclas de mesmo significado (caso o firmware
esconda algum botão do GLFW) e fornece o atalho de saída; analógicos, R1/R2 e
L3/R3 ficam só com o GLFW, para não sintonizar duas vezes nem clicar onde o
cursor oculto estiver.

Se um firmware não expuser o controle ao GLFW (o `log.txt` mostra
`Handheld input: native gamepad not detected` e aparece um aviso na tela),
crie `sdrpp-x55/controls.cfg` com:

```bash
GPTK_PROFILE=fallback
```

O launcher passa a usar `sdrpp-fallback.gptk`: analógico direito como mouse
do sistema, R2 clique esquerdo, R1 clique direito, analógico esquerdo como
direcional.

## Estado da validação

`smoke-result.json` no pacote registra a verificação executada durante o build.
Ela usa o executável ARM64, Xvfb e llvmpipe a 1280×720, sem receptor e sem
hardware de áudio. Confere as interfaces Handheld e desktop, os quatro módulos
e a ausência de crash quando nenhum dispositivo de áudio está disponível.

**A base 0.4 foi validada no X55 real:** inicialização pelo PortMaster,
Westonpack/GL4ES, áudio sem cortes, receptores RTL-SDR genéricos e RTL-SDR Blog
V4. Ela está preservada em `backups/x55/sdrpp-x55-stable-0.4/` no repositório.
**Ainda pendente (0.5 e 0.6):** validar no aparelho o mouse virtual com
R2/R1, o mapeamento do gamepad com o novo `sdrpp.gptk`, a alternância
Handheld/desktop, a legibilidade da UI e o scanner. A configuração de FFT é um
ponto de partida, não uma medição de desempenho.

O pacote usa librtlsdr 2.0.3, com suporte ao RTL-SDR Blog V4 e liberação
automática do driver DVB quando possível. O driver anterior, librtlsdr 0.6.0,
funcionava com dongles genéricos, mas não com o V4 testado.

O launcher configura períodos de áudio de 50 ms e quatro buffers. O callback
não bloqueia a thread ALSA se um bloco do DSP atrasar; nesse caso entrega
silêncio apenas naquele bloco, evitando uma cascata de underruns. Isso
acrescenta alguma latência, mas não altera a recepção. Para testar outro valor, defina
`SDRPP_AUDIO_BUFFER_MS` antes de iniciar; são aceitos valores de 10 a 250 ms.
Se ainda houver cortes, reduza a taxa do RTL-SDR para 1,024 ou 1,536 MS/s e a
FFT para 4096 pontos.
O pacote usa bibliotecas do firmware para glibc, libstdc++, ALSA e a pilha gráfica.
Veja `build-info.json` para as versões compiladas e os símbolos glibc exigidos.

Se voltar ao menu, consulte `sdrpp-x55/log.txt`. Se a interface abrir sem som,
verifique o dispositivo no menu Sinks. Se o receptor não aparecer, confira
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
ARM64 no Xvfb uma vez por tela da Handheld UI, a 100% e 150%, e grava
`build-x55/screenshots/<tela>-<escala>.png`. A variável
`SDRPP_HANDHELD_SCREEN` (`menu`, `radio`, `presets`, `scanner`, `source`,
`audio`, `display`, `settings`, `exit`, `quick`) abre uma tela direto na
inicialização e serve também para depuração.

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

### 0.6 (em desenvolvimento)

- Cliques do mouse virtual em R2/R1, volume em L1/L2, Start longo alterna a
  interface; gamepad e mouse virtual também na interface desktop.
- Perfil gptokeyb mínimo por padrão e `sdrpp-fallback.gptk` opcional.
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

SDR++ é GPL-3.0; veja `licenses/` no pacote e `license` no código-fonte.

Referências: [SDR++](https://github.com/AlexandreRouma/SDRPlusPlus),
[Westonpack](https://github.com/binarycounter/Westonpack/wiki),
[gptokeyb](https://portmaster.games/gptokeyb-documentation.html).

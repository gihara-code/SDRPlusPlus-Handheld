# SDR++ X55 — Handheld UI experimental 0.5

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

O launcher do X55 já usa `--handheld`. Em uma instalação comum, inicie com
`sdrpp --handheld`; use `sdrpp --desktop` para forçar a interface clássica.

| Controle | Ação |
|---|---|
| Direcional esquerda/direita | Sintonizar ou alterar valor |
| Direcional cima/baixo | Passo maior/menor na tela principal; navegar nos menus |
| Analógico esquerdo X | Sintonização contínua com aceleração |
| Analógico esquerdo Y | Rolar menus quando o mouse virtual estiver ativo |
| Analógico direito | Mover o cursor virtual; ativa automaticamente o modo mouse |
| A | Abrir/confirmar pelo foco ou clicar e arrastar no modo mouse |
| B | Voltar |
| X | Próxima largura de filtro; durante scanner: salvar frequência |
| Y | Abrir presets; em Presets, salvar estação atual |
| L1 / R1 | Diminuir/aumentar passo de sintonia |
| L2 / R2 | Diminuir/aumentar volume |
| Select | Mute |
| Start | Menu principal |
| R3 | Clique direito no modo mouse virtual |
| Atalho de saída do PortMaster | Encerrar (normalmente Select + Start) |

O menu principal oferece Radio, Presets, Scanner, Source, Audio, Display,
Settings, Start/Stop e Exit. Presets usam o Frequency Manager real. O scanner
varre sem bloquear áudio ou renderização e segura quando o SNR ultrapassa o
limite configurado. As preferências são persistidas em `conf/config.json`.
O menu Radio inclui perfis FM Broadcast, AM Broadcast, Airband, NFM, SSB e CW.
Basic mantém só os controles essenciais; Advanced libera squelch, AGC, ganho
RF e sample rate do RTL-SDR.

A entrada alterna automaticamente entre três modos. O direcional e os botões
de navegação restauram o foco lógico de gamepad; o analógico direito ativa o
mouse virtual; mover um mouse físico entrega novamente o cursor ao mouse real.
O cursor virtual funciona também diretamente sobre spectrum e waterfall. Ele
some após três segundos parado por padrão, reaparecendo ao mover ou clicar.
Em **Settings** é possível ligar/desligar o mouse virtual e ajustar
sensibilidade, deadzone, aceleração, tamanho do cursor e ocultação automática.
Essas opções também são persistidas em `conf/config.json`.

O caminho principal lê o gamepad diretamente pelo GLFW. Se um firmware não
expuser o controle dessa forma, o arquivo `sdrpp.gptk` mantém o fallback:
analógico direito como mouse, A como clique esquerdo, R3 como clique direito,
direcional como foco e L3 como confirmação por teclado.

## Estado da validação

`smoke-result.json` no pacote registra a verificação executada durante o build.
Ela usa o executável ARM64, Xvfb e llvmpipe a 1280×720, sem receptor e sem
hardware de áudio. Confere as interfaces Handheld e desktop, os quatro módulos
e a ausência de crash quando nenhum dispositivo de áudio está disponível.

**A base 0.4 foi validada no X55 real:** inicialização pelo PortMaster,
Westonpack/GL4ES, áudio sem cortes, receptores RTL-SDR genéricos e RTL-SDR Blog
V4. Ela está preservada em `backups/x55/sdrpp-x55-stable-0.4/` no repositório.
**Ainda pendente para 0.5:** validar no aparelho o mouse virtual, o mapeamento
do gamepad, a legibilidade da nova UI e o scanner. A configuração de FFT é um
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

SDR++ é GPL-3.0; veja `licenses/` no pacote e `license` no código-fonte.

Referências: [SDR++](https://github.com/AlexandreRouma/SDRPlusPlus),
[Westonpack](https://github.com/binarycounter/Westonpack/wiki),
[gptokeyb](https://portmaster.games/gptokeyb-documentation.html).

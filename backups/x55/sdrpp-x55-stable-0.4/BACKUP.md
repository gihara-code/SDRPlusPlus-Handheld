# Backup estável do SDR++ X55 0.4

Backup criado em 2026-09-19 após validação no Powkiddy X55 real com ROCKNIX
e PortMaster.

## Conteúdo

- Os arquivos históricos `sdrpp-x55-stable-0.4.zip` e
  `sdrpp-x55-stable-0.4-source.tar.gz` não permanecem na árvore pública;
  devem ser reproduzidos a partir do código correspondente.
- `build-info.json`: toolchain, imagem de build e versões das dependências.
- `SHA256SUMS`: registro dos hashes dos arquivos históricos.

## Validação física relatada

- Interface gráfica e controles básicos funcionando.
- RTL-SDR Blog V4 detectado e funcionando.
- Dois receptores RTL-SDR genéricos detectados e funcionando.
- Reprodução de áudio sem cortes com o callback não bloqueante.
- Nenhum underrun ALSA no log final de aproximadamente cinco minutos.

O campo `device_tested` em `build-info.json` é produzido pelo smoke test
automatizado antes da validação física e, por isso, permanece `false`.

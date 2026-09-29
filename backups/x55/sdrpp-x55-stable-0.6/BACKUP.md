# Backup estável do SDR++ X55 0.6

Backup criado em 2026-09-25 após validação no Powkiddy X55 real. Corresponde
ao commit `7d1d615` (tag `x55-stable-0.6`).

## Conteúdo

- Os arquivos históricos `sdrpp-x55-stable-0.6.zip` e
  `sdrpp-x55-stable-0.6-source.tar.gz` não permanecem na árvore pública;
  podem ser reproduzidos a partir do commit `7d1d615`.
- `build-info.json`: toolchain, imagem de build e versões das dependências.
- `SHA256SUMS`: registro dos hashes dos arquivos históricos.

## Validação física relatada

- Mouse virtual funcionando pelos analógicos do X55, com o mapeamento SDL do
  PortMaster aplicado pelo próprio SDR++ (o GLFW 3.3 o rejeitava).
- Recepção nos dongles RTL-SDR funcionando.
- Testes automatizados aprovados no build (fluxo de áudio, mouse virtual,
  bandas, scanner e mapeamentos de gamepad).

O campo `device_tested` em `build-info.json` é produzido pelo smoke test
automatizado antes da validação física e, por isso, permanece `false`.

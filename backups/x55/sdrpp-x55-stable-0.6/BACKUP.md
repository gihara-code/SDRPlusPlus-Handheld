# Backup estável do SDR++ X55 0.6

Backup criado em 2026-09-25 após validação no Powkiddy X55 real. Corresponde
ao commit `7d1d615` (tag `x55-stable-0.6`).

## Conteúdo

- `sdrpp-x55-stable-0.6.zip`: pacote instalável.
- `sdrpp-x55-stable-0.6-source.tar.gz`: código-fonte e scripts usados no build
  (idêntico ao commit `7d1d615`).
- `build-info.json`: toolchain, imagem de build e versões das dependências.
- `SHA256SUMS`: hashes para conferir a integridade dos arquivos.

## Validação física relatada

- Mouse virtual funcionando pelos analógicos do X55, com o mapeamento SDL do
  PortMaster aplicado pelo próprio SDR++ (o GLFW 3.3 o rejeitava).
- Recepção nos dongles RTL-SDR funcionando.
- Testes automatizados aprovados no build (fluxo de áudio, mouse virtual,
  bandas, scanner e mapeamentos de gamepad).

O campo `device_tested` em `build-info.json` é produzido pelo smoke test
automatizado antes da validação física e, por isso, permanece `false`.

# Backup do SDR++ R35S/R36S 0.7

Backup criado em 2026-09-27. Corresponde ao commit `3dfcf8e` (tag
`r36s-0.7`). Não é marcado como estável: o áudio em mono com este pacote e
os analógicos ainda não foram confirmados no aparelho.

## Conteúdo

- `sdrpp-r36s-0.7.zip`: pacote instalável.
- `sdrpp-r36s-0.7-source.tar.gz`: código-fonte e scripts usados no build
  (idêntico ao commit `3dfcf8e`, sem `backups/`).
- `build-info.json`: toolchain, imagem de build e versões das dependências.
- `SHA256SUMS`: hashes para conferir a integridade dos arquivos.

## Validação física relatada (R35S, ROCKNIX)

- O ROCKNIX identifica o aparelho como R33S (`DEVICE_NAME=R33S`).
- Interface a 640×480 pelo Westonpack/GL4ES, layout compacto aprovado.
- Recepção FM funcionando (sintonizador Fitipower FC0013).
- Áudio com cliques em estéreo, mesmo sem waterfall e a 250 kS/s; perfeito
  com o estéreo desligado. Este pacote usa FM em mono por padrão.
- Botões lidos direto de `/dev/input` (o GLFW não lista o controle). O
  `r33s_joypad` não tem eixos com o device tree do R33S; o device tree do R36S
  foi selecionado depois e os analógicos ainda precisam ser testados.
- O runtime `weston_pkg_0.2.squashfs` precisa estar em
  `ports/PortMaster/libs/` (o aparelho estava sem internet no primeiro teste).

O R36S não foi testado. O campo `device_tested` em `build-info.json` vem do
smoke test automatizado e permanece `false`.

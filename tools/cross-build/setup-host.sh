#!/usr/bin/env bash
# Ferramentas do host (Ubuntu no WSL) para o cross-build. Rodar como root, uma vez, antes de setup-sysroot.sh.
set -euxo pipefail
apt-get update
apt-get install -y clang lld llvm cmake ninja-build pkg-config git python3 patchelf file binutils \
  mmdebstrap debian-archive-keyring libwayland-dev libwayland-bin qemu-user python3-mako

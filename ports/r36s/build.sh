#!/usr/bin/env bash
# R35S/R36S package. The binary is the X55's (same ROCKNIX, aarch64 and
# builder): compile runs ports/x55/build.sh, and packaging reads its output
# from build-x55/cmake.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
IMAGE="${SDRPP_BUILDER_IMAGE:-sha256:5a5e8cfd1a2c04d602ef4c94904ce4ca5a2d430feb01490c2e0eccfa69884521}"
MODE="${1:-all}"
case "$MODE" in all|compile|package|screenshots) ;; *) echo "Usage: bash ports/r36s/build.sh [all|compile|package|screenshots]"; exit 2;; esac

if [[ "$MODE" == all || "$MODE" == compile ]]; then
    SDRPP_BUILDER_IMAGE="$IMAGE" bash "$ROOT/ports/x55/build.sh" compile
fi

IMAGE_ID="$(docker image inspect "$IMAGE" --format '{{.Id}}')"
mkdir -p "$ROOT/build-r36s"
run() {
    docker run --rm --pull=never --platform=linux/arm64 --network=none \
        --cap-drop=ALL --security-opt=no-new-privileges \
        --user "$(id -u):$(id -g)" \
        --mount "type=bind,src=$ROOT,dst=/src,readonly" \
        --mount "type=bind,src=$ROOT/build-x55,dst=/build,readonly" \
        --mount "type=bind,src=$ROOT/build-r36s,dst=/out" \
        --workdir /out -e SDRPP_PORT=r36s -e SDRPP_BUILD=/build -e SDRPP_IMAGE_ID="$IMAGE_ID" \
        "$IMAGE_ID" bash "/src/ports/r36s/$1"
}

if [[ "$MODE" == all || "$MODE" == package ]]; then
    run package.sh 2>&1 | tee -a "$ROOT/build-r36s/package.log"
fi
# Slow (one start per screen and scale); run explicitly after packaging.
if [[ "$MODE" == screenshots ]]; then
    run screenshots.sh 2>&1 | tee "$ROOT/build-r36s/screenshots.log"
fi

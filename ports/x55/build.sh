#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
IMAGE="${SDRPP_BUILDER_IMAGE:-sha256:5a5e8cfd1a2c04d602ef4c94904ce4ca5a2d430feb01490c2e0eccfa69884521}"
MODE="${1:-all}"
case "$MODE" in all|compile|package|screenshots) ;; *) echo "Usage: bash ports/x55/build.sh [all|compile|package|screenshots]"; exit 2;; esac

IMAGE_ID="$(docker image inspect "$IMAGE" --format '{{.Id}}')"
mkdir -p "$ROOT/build-x55"
run() {
    docker run --rm --pull=never --platform=linux/arm64 --network=none \
        --cap-drop=ALL --security-opt=no-new-privileges \
        --user "$(id -u):$(id -g)" \
        --mount "type=bind,src=$ROOT,dst=/src,readonly" \
        --mount "type=bind,src=$ROOT/build-x55,dst=/out" \
        --workdir /out -e JOBS="${JOBS:-1}" -e SDRPP_IMAGE_ID="$IMAGE_ID" \
        "$IMAGE_ID" bash "/src/ports/x55/$1"
}

if [[ "$MODE" == all || "$MODE" == compile ]]; then
    run compile.sh 2>&1 | tee -a "$ROOT/build-x55/compile.log"
fi
if [[ "$MODE" == all || "$MODE" == package ]]; then
    run package.sh 2>&1 | tee -a "$ROOT/build-x55/package.log"
fi
# Slow (one start per screen and scale); run explicitly after packaging.
if [[ "$MODE" == screenshots ]]; then
    run screenshots.sh 2>&1 | tee "$ROOT/build-x55/screenshots.log"
fi

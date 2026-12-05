#!/usr/bin/env bash
# Linux build:  bash build.sh            -> builds the app into ./build
#               bash build.sh tests      -> builds and runs the engine tests (no JUCE needed)
# Env: JUCE_DIR=/path/to/JUCE  JOBS=2
# Deps no Ubuntu/Debian:
#   sudo apt install libasound2-dev libjack-jackd2-dev libcurl4-openssl-dev \
#     libfreetype6-dev libfontconfig1-dev libx11-dev libxcomposite-dev \
#     libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev libxrender-dev \
#     libxkbcommon-dev libgl1-mesa-dev libglu1-mesa-dev ladspa-sdk
# Deps no Arch/CachyOS:
#   sudo pacman -S alsa-lib jack2 freetype2 fontconfig libx11 libxcomposite \
#     libxcursor libxext libxinerama libxrandr libxrender libxkbcommon mesa \
#     curl ladspa base-devel cmake
# JUCE: usa ./JUCE se existir (vendored), senao baixa do GitHub
# (JUCE_DIR=... para outro caminho). Se o build morrer com o compilador
# sendo encerrado ("Killed", falta de RAM), rode com JOBS=1 ou JOBS=2.
set -euo pipefail
cd "$(dirname "$0")"
JOBS="${JOBS:-$(nproc)}"
if [ "${1:-}" = "tests" ]; then
  cmake -S . -B core-build -DASH_CORE_ONLY=ON -DCMAKE_BUILD_TYPE=Release
  cmake --build core-build --parallel "$JOBS"
  ctest --test-dir core-build --output-on-failure
  exit 0
fi
args=(-S . -B build -DCMAKE_BUILD_TYPE=Release)
if [ -n "${JUCE_DIR:-}" ]; then
  args+=("-DJUCE_DIR=${JUCE_DIR}")
elif [ -d "$PWD/JUCE" ]; then
  args+=("-DJUCE_DIR=$PWD/JUCE")
fi
cmake "${args[@]}"
cmake --build build --target ASH45 --parallel "$JOBS"
echo
echo "Pronto: build/ASH45_artefacts/Release/ASH Studio 45 Native"
echo "Rodar: ./launch.sh"

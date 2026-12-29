#!/usr/bin/env bash
set -euo pipefail

HOST_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
IMAGE_NAME="vesc-linux-builder:ready"

BRANCH="master"
BUILD_CONFIG="release"

for arg in "$@"; do
  case "$arg" in
    --original)
      BUILD_CONFIG="release_lin build_original"
      ;;
    -h|--help)
      echo "Usage: $0 [branch_or_tag] [--original]"
      echo "Examples:"
      echo "  $0                      # Build full AppImage from 'master'"
      echo "  $0 release_8_00         # Build full AppImage from 'release_8_00'"
      echo "  $0 master --original    # Build original-only variant"
      exit 0
      ;;
    *)
      BRANCH="$arg"
      ;;
  esac
done

DOCKER_CMD="docker"
if ! docker info >/dev/null 2>&1; then
  DOCKER_CMD="sudo docker"
fi

$DOCKER_CMD run --rm -it \
  -e USER=builder \
  -e BUILD_BRANCH="$BRANCH" \
  -e BUILD_CONFIG="$BUILD_CONFIG" \
  -e APPIMAGE_EXTRACT_AND_RUN=1 \
  -v "$HOST_DIR":/host-files \
  "$IMAGE_NAME" \
  bash -c '
    set -e
    export PATH=/opt/Qt/6.12.0/gcc_64/bin:$PATH

    cd /home/builder/vesc_tool
    git fetch origin "$BUILD_BRANCH" --depth 1
    git checkout -B "$BUILD_BRANCH" FETCH_HEAD
    # Older branches do not have these
    if [ -f update_documentation.sh ]; then ./update_documentation.sh; fi
    if [ -f update_packages.sh ]; then ./update_packages.sh; fi

    rm -rf build/lin/*
    mkdir -p build/lin
    cd build/lin

    qmake /home/builder/vesc_tool/vesc_tool.pro \
      "CONFIG+=$BUILD_CONFIG" \
      "CONFIG-=qml_debug" \
      "CONFIG+=qtquickcompiler" \
      "CONFIG-=separate_debug_info"
    make -j"$(nproc)"

    cd /home/builder/vesc_tool/build_appimage
    chmod +x appimagetool-x86_64.AppImage
    ./build_appimage

    sudo cp -v /home/builder/vesc_tool/build_appimage/VESC_Tool-x86_64.AppImage /host-files/
    sudo chown '"$(id -u):$(id -g)"' /host-files/VESC_Tool-x86_64.AppImage
    echo "Done! AppImage exported to '"$HOST_DIR"'/VESC_Tool-x86_64.AppImage"
  '


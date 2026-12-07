#!/usr/bin/env bash
set -euo pipefail

HOST_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
IMAGE_NAME="vesc-win64-builder:ready"

BRANCH="master"
UNSIGNED_MODE=""

# Parse arguments: branch/tag name and/or --unsigned
for arg in "$@"; do
  case "$arg" in
    --unsigned)
      UNSIGNED_MODE="--unsigned"
      ;;
    -h|--help)
      echo "Usage: $0 [branch_or_tag] [--unsigned]"
      echo "Examples:"
      echo "  $0                      # Build & sign 'master'"
      echo "  $0 release_8_00         # Build & sign 'release_8_00'"
      echo "  $0 release_8_00 --unsigned"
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

# Only enable X11 forwarding when DISPLAY is set and not forcing --unsigned
DISPLAY_ARGS=()
if [ -n "${DISPLAY:-}" ] && [ "$UNSIGNED_MODE" != "--unsigned" ]; then
  xhost +local:docker >/dev/null 2>&1 || true
  DISPLAY_ARGS=(-e DISPLAY="$DISPLAY" -v /tmp/.X11-unix:/tmp/.X11-unix)
fi

$DOCKER_CMD run --rm -it \
  "${DISPLAY_ARGS[@]}" \
  -e USER=builder \
  -e LANG=en_US.UTF-8 \
  -e LC_ALL=en_US.UTF-8 \
  -e BUILD_BRANCH="$BRANCH" \
  -e UNSIGNED_MODE="$UNSIGNED_MODE" \
  -v "$HOST_DIR":/host-files \
  "$IMAGE_NAME" \
  bash -c '
    set -e
    if [ -x /opt/SimplySignDesktop/SimplySignDesktop_start ] && [ "$UNSIGNED_MODE" != "--unsigned" ] && [ -n "${DISPLAY:-}" ]; then
      mkdir -p /tmp/runtime-builder && chmod 700 /tmp/runtime-builder
      export XDG_RUNTIME_DIR=/tmp/runtime-builder

      sudo service dbus start >/dev/null
      sudo service pcscd start >/dev/null
      eval $(dbus-launch --sh-syntax)

      stalonetray --geometry 1x1+100+100 --icon-size 32 >/dev/null 2>&1 &
      sleep 1
      /opt/SimplySignDesktop/SimplySignDesktop_start >/dev/null 2>&1 &

      echo "============================================================"
      echo "Target branch/tag: $BUILD_BRANCH"
      echo "1. Click the SimplySign tray icon and log in with your OTP"
      echo "   (or skip login to produce an unsigned build)."
      echo "2. Press [ENTER] here to fetch, build & package."
      echo "============================================================"
      read -r
    else
      echo "Building unsigned win64 release for branch/tag: $BUILD_BRANCH..."
    fi

    cd /home/builder/vesc_tool
    git fetch origin "$BUILD_BRANCH" --depth 1
    git checkout -B "$BUILD_BRANCH" FETCH_HEAD
    ./build_win64.sh

    sudo cp -v /home/builder/vesc_tool/vesc_tool_*_win64.exe /home/builder/vesc_tool/vesc_tool_*_win64.zip /host-files/
    sudo chown '"$(id -u):$(id -g)"' /host-files/vesc_tool_*_win64.*
    echo "Done! Files for [$BUILD_BRANCH] exported to '"$HOST_DIR"'"
  '

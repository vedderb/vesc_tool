#!/usr/bin/env bash
set -euo pipefail

HOST_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
IMAGE_NAME="vesc-win64-builder:ready"

# Allow local Docker X11 display connections
xhost +local:docker >/dev/null

# Use sudo automatically if current shell session hasn't refreshed the docker group
DOCKER_CMD="docker"
if ! docker info >/dev/null 2>&1; then
  DOCKER_CMD="sudo docker"
fi

$DOCKER_CMD run --rm -it \
  -e DISPLAY="$DISPLAY" \
  -e USER=builder \
  -e LANG=en_US.UTF-8 \
  -e LC_ALL=en_US.UTF-8 \
  -v /tmp/.X11-unix:/tmp/.X11-unix \
  -v "$HOST_DIR":/host-files \
  "$IMAGE_NAME" \
  bash -c '
    set -e
    mkdir -p /tmp/runtime-builder && chmod 700 /tmp/runtime-builder
    export XDG_RUNTIME_DIR=/tmp/runtime-builder

    sudo service dbus start >/dev/null
    sudo service pcscd start >/dev/null
    eval $(dbus-launch --sh-syntax)

    stalonetray --geometry 1x1+100+100 --icon-size 32 >/dev/null 2>&1 &
    sleep 1
    /opt/SimplySignDesktop/SimplySignDesktop_start >/dev/null 2>&1 &

    echo "============================================================"
    echo "1. Click the SimplySign tray icon and log in with your OTP."
    echo "2. Press [ENTER] here once logged in to pull, build & sign."
    echo "============================================================"
    read -r

    cd /home/builder/vesc_tool
    git pull
    ./build_win64.sh

    sudo cp -v /home/builder/vesc_tool/vesc_tool_*_win64.exe /home/builder/vesc_tool/vesc_tool_*_win64.zip /host-files/
    sudo chown '"$(id -u):$(id -g)"' /host-files/vesc_tool_*_win64.*
    echo "Done! Signed files exported to '"$HOST_DIR"'"
  '

#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
IMAGE_NAME="vesc-android-builder:ready"
GIT_HOST="github.com"
GIT_REPO="vedderb/vesc_tool.git"
REPO_URL="https://${GIT_HOST}/${GIT_REPO}"

BRANCH="master"
EXPORT_AAB=0
USE_LOCAL=0

for arg in "$@"; do
    case "$arg" in
        --aab)
            EXPORT_AAB=1
            ;;
        --local)
            USE_LOCAL=1
            ;;
        -h|--help)
            echo "Usage: $0 [branch_or_tag] [--aab] [--local]"
            echo "  --aab    Also export the Google Play Store bundle (.aab)"
            echo "  --local  Mount $(dirname "$SCRIPT_DIR") instead of cloning from GitHub"
            exit 0
            ;;
        *)
            BRANCH="$arg"
            ;;
    esac
done

DOCKER_ARGS=(
    --rm
    -v "${SCRIPT_DIR}:/out"
    -v "vesc-android-gradle-cache:/root/.gradle"
    -e EXPORT_AAB="${EXPORT_AAB}"
    -e USE_LOCAL="${USE_LOCAL}"
    -e REPO_URL="${REPO_URL}"
    -e HOST_UID="$(id -u)"
    -e HOST_GID="$(id -g)"
)

if [ "${USE_LOCAL}" -eq 1 ]; then
    LOCAL_REPO_DIR="$(dirname "${SCRIPT_DIR}")"
    OUT_PREFIX="local"
    "${LOCAL_REPO_DIR}/update_documentation.sh"
    "${LOCAL_REPO_DIR}/update_packages.sh"
    "${LOCAL_REPO_DIR}/update_android_openssl.sh"
    DOCKER_ARGS+=(-v "${LOCAL_REPO_DIR}:/workspace/vesc_tool")
    echo "Building VESC Tool for Android from local working tree (${LOCAL_REPO_DIR})..."
else
    OUT_PREFIX="${BRANCH}"
    echo "Building VESC Tool for Android (branch/tag: ${BRANCH})..."
fi

DOCKER_ARGS+=(-e BRANCH="${BRANCH}" -e OUT_PREFIX="${OUT_PREFIX}")

DOCKER_CMD="docker"
if ! docker info >/dev/null 2>&1; then
    DOCKER_CMD="sudo docker"
fi

$DOCKER_CMD run "${DOCKER_ARGS[@]}" \
    "${IMAGE_NAME}" \
    bash -c '
        set -euo pipefail

        PROJECT_DIR="/workspace/vesc_tool"

        if [ "${USE_LOCAL}" -eq 0 ]; then
            git clone --depth 1 --branch "${BRANCH}" "${REPO_URL}" "$PROJECT_DIR"
            # Older branches do not have these
            if [ -f "$PROJECT_DIR/update_documentation.sh" ]; then "$PROJECT_DIR/update_documentation.sh"; fi
            if [ -f "$PROJECT_DIR/update_packages.sh" ]; then "$PROJECT_DIR/update_packages.sh"; fi
            if [ -f "$PROJECT_DIR/update_android_openssl.sh" ]; then "$PROJECT_DIR/update_android_openssl.sh"; fi
        fi

        BUILD_ROOT="$PROJECT_DIR/build/android"
        STAGING_DIR="$BUILD_ROOT/android-build"
        JSON_FILE="$BUILD_ROOT/arm64/android-vesc_tool-deployment-settings.json"

        rm -rf "$BUILD_ROOT"
        mkdir -p "$BUILD_ROOT/arm64" "$BUILD_ROOT/armv7" "$STAGING_DIR"

        # 1. Build arm64-v8a
        cd "$BUILD_ROOT/arm64"
        /opt/Qt/6.12.0/android_arm64_v8a/bin/qmake "$PROJECT_DIR/vesc_tool.pro" \
            "CONFIG+=release" \
            "CONFIG-=qml_debug" \
            "CONFIG+=qtquickcompiler" \
            "CONFIG-=separate_debug_info" \
            "ANDROID_ABIS=arm64-v8a" \
            "ANDROID_ABIS+=armeabi-v7a"
        make -j"$(nproc)"
        make install INSTALL_ROOT="$STAGING_DIR"

        # 2. Build armeabi-v7a
        cd "$BUILD_ROOT/armv7"
        /opt/Qt/6.12.0/android_armv7/bin/qmake "$PROJECT_DIR/vesc_tool.pro" \
            "CONFIG+=release" \
            "CONFIG-=qml_debug" \
            "CONFIG+=qtquickcompiler" \
            "CONFIG-=separate_debug_info" \
            "ANDROID_ABIS=armeabi-v7a"
        make -j"$(nproc)"
        make install INSTALL_ROOT="$STAGING_DIR"

        # 3. Map per-ABI Qt paths in the deployment JSON
        sed -i '\''s|"qt": "/opt/Qt/6.12.0/android_arm64_v8a"|"qt": {"arm64-v8a": "/opt/Qt/6.12.0/android_arm64_v8a", "armeabi-v7a": "/opt/Qt/6.12.0/android_armv7"}|'\'' "$JSON_FILE"

        # 4. Package both ABIs into a single signed APK (and AAB)
        cd "$BUILD_ROOT/arm64"
        /opt/Qt/6.12.0/gcc_64/bin/androiddeployqt \
            --input "$JSON_FILE" \
            --output "$STAGING_DIR" \
            --gradle \
            --release \
            --aab \
            --sign "$PROJECT_DIR/vesc_not_play_key.keystore" vesc_key2 \
            --storepass abc123456

        cd "$PROJECT_DIR"
        cp "$STAGING_DIR/build/outputs/apk/release/android-build-release-signed.apk" "/out/vesc_tool_${OUT_PREFIX}_android.apk"
        chown "${HOST_UID}:${HOST_GID}" "/out/vesc_tool_${OUT_PREFIX}_android.apk"

        if [ "${EXPORT_AAB}" -eq 1 ]; then
            cp "$STAGING_DIR/build/outputs/bundle/release/android-build-release.aab" "/out/vesc_tool_${OUT_PREFIX}_android.aab"
            chown "${HOST_UID}:${HOST_GID}" "/out/vesc_tool_${OUT_PREFIX}_android.aab"
        fi

        rm -rf "$BUILD_ROOT"
    '

echo "Done! Output written to ${SCRIPT_DIR}/vesc_tool_${OUT_PREFIX}_android.apk"


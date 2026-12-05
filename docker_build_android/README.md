# Android Multi-ABI APK/AAB Build Setup (Docker)

Guide for building the **Ubuntu 24.04** Android cross-compilation Docker image with **Qt 6.12.0** (`arm64-v8a`, `armeabi-v7a`), **OpenJDK 21**, and **Android NDK 27.2.12479018** to compile **VESC Tool for Android**.

## 1. Build the Docker Image (`vesc-android-builder:ready`)

```bash
docker build -t vesc-android-builder:ready .
```
* **Disk Space:** Requires ~20 GB free during build (~12 GB final image).

## 2. Compile & Package Android APK / AAB

```bash
chmod +x ./build_android_docker.sh
./build_android_docker.sh [branch_or_tag] [--aab] [--local]
```

### Examples
* **Default (`master`):** `./build_android_docker.sh` -> `vesc_tool_master_android.apk`
* **Release/Tag:** `./build_android_docker.sh release_8_00` -> `vesc_tool_release_8_00_android.apk`
* **Local Working Tree:** `./build_android_docker.sh --local` -> mounts `..` directly instead of cloning, outputs `vesc_tool_local_android.apk`
* **App Bundle (`.aab`):** Append `--aab` (e.g., `./build_android_docker.sh --aab` or `./build_android_docker.sh --local --aab`) to export `.aab` alongside `.apk`.

## Notes

* **Signing:** Uses the repository's dummy test keystore (`vesc_not_play_key.keystore`) for direct device installation.
* **Gradle Cache:** Persisted in a named Docker volume (`vesc-android-gradle-cache`).
* **Ownership:** Exported `.apk` and `.aab` artifacts automatically `chown` to your host UID/GID.


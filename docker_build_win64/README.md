# Windows 64-bit Cross-Compilation & EV Signing Setup (Docker)

This guide explains how to install the latest **Docker Engine** on any Ubuntu desktop host, optionally download **Certum SimplySign Desktop**, build the **Ubuntu 26.04** cross-compilation image, and compile/sign **VESC Tool for Windows (`win64`)** from any branch or tag.

---

## 1. Install Docker Engine on Any Ubuntu Host

> **Important:** Do **not** install Docker via `snap` (`sudo snap install docker`). Snap confinement blocks X11 display forwarding (`/tmp/.X11-unix`) required for the SimplySign Desktop login window. Use Docker's official `apt` repository instead.

### 1.1 Remove Conflicting Packages (If Present)
```bash
sudo snap remove --purge docker 2>/dev/null || true
for pkg in docker.io docker-doc docker-compose docker-compose-v2 podman-docker containerd runc; do
  sudo apt-get remove -y "\$pkg" 2>/dev/null || true
done
```

### 1.2 Add Docker's Official GPG Key & Repository
This automatically detects your Ubuntu release codename (e.g., `jammy`, `noble`, `resolute`) and CPU architecture:

```bash
DOCKER_HOST_DOMAIN="https://docker.com"
DOCKER_REPO_PATH="linux/ubuntu"
UBUNTU_CODENAME=\$(. /etc/os-release && echo "\({UBUNTU_CODENAME:-\)VERSION_CODENAME}")

sudo apt-get update
sudo apt-get install -y ca-certificates curl
sudo install -m 0755 -d /etc/apt/keyrings
sudo curl -fsSL "https://\({DOCKER_HOST_DOMAIN}/\){DOCKER_REPO_PATH}/gpg" -o /etc/apt/keyrings/docker.asc
sudo chmod a+r /etc/apt/keyrings/docker.asc

echo "deb [arch=\((dpkg --print-architecture) signed-by=/etc/apt/keyrings/docker.asc] https://\){DOCKER_HOST_DOMAIN}/\({DOCKER_REPO_PATH}\){UBUNTU_CODENAME} stable" | \
  sudo tee /etc/apt/sources.list.d/docker.list > /dev/null
```

### 1.3 Install Docker Engine
```bash
sudo apt-get update
sudo apt-get install -y docker-ce docker-ce-cli containerd.io docker-buildx-plugin docker-compose-plugin
```

### 1.4 Allow Running Docker Without `sudo`
```bash
sudo groupadd -f docker
sudo usermod -aG docker "\$USER"
sudo systemctl restart docker.socket docker.service
newgrp docker
```

Verify Docker works without `sudo`:
```bash
docker ps
```
*(Log out and log back into Ubuntu once so all new terminal sessions inherit the `docker` group automatically.)*

---

## 2. Download Certum SimplySign Desktop (Optional — Only Needed for Signed Releases)

If you only want **unsigned** Windows builds, skip straight to **Section 3**.

To produce **EV code-signed** `.exe` releases:
1. Open [Certum's Software Download Page](https://certum.eu) in your browser.
2. Download **SimplySign Desktop** (or **proCertum SmartSign**) for **Linux (Ubuntu / Debian 64-bit)**:
   * Example filename: `SimplySignDesktop-2.9.16-9.4.5.0-x86_64-prod-ubuntu.bin`
3. Place the downloaded `SimplySignDesktop-*.bin` file into the same directory as `Dockerfile` and `build_win64_docker.sh` **before** running `docker build`.

---

## 3. Build the Docker Image (`vesc-win64-builder:ready`)

From the directory containing `Dockerfile` (and optionally `SimplySignDesktop-*.bin`), run:

```bash
docker build -t vesc-win64-builder:ready .
```

* **Disk space required:** ~8.2 GB for the finished image (allow ~14 GB free during the build).
* **Rebuild from scratch:** If `install_win64_toolchain.sh` is updated upstream and you want to rebuild the toolchain layer:
  ```bash
  docker build --no-cache -t vesc-win64-builder:ready .
  ```

---

## 4. Compile & Package Windows 64-bit Builds

Make the launcher script executable once:
```bash
chmod +x ./build_win64_docker.sh
```

### Usage
```bash
./build_win64_docker.sh [branch_or_tag] [--unsigned]
```

* **Build & sign `master` (default):**
  ```bash
  ./build_win64_docker.sh
  ```
* **Build & sign a specific release branch or tag:**
  ```bash
  ./build_win64_docker.sh release_8_00
  ```
* **Build unsigned (headless / no SimplySign):**
  ```bash
  ./build_win64_docker.sh --unsigned
  ./build_win64_docker.sh release_8_00 --unsigned
  ```

### Interactive Signing Flow (When SimplySign Is Installed)
1. A small **`stalonetray`** window appears near the top-left of your desktop containing the **SimplySign** tray icon.
2. Click the tray icon, select **Connect / Log in**, and authenticate with your Certum email and one-time password (OTP) from the SimplySign mobile app (or skip login to build unsigned).
3. Return to the terminal and press **`[ENTER]`**.
4. The container fetches the requested branch/tag, runs `./build_win64.sh`, signs the executable with `osslsigncode` (if logged in), and exports `vesc_tool_*_win64.exe` and `vesc_tool_*_win64.zip` into the script's directory.

---

## 5. Verify the `.exe` Code Signature (Optional)

On your Ubuntu host, install `osslsigncode` and verify the exported executable:

```bash
sudo apt-get update && sudo apt-get install -y osslsigncode
osslsigncode verify -CAfile /etc/ssl/certs/ca-certificates.crt -in ./vesc_tool_*_win64.exe
```

Look for **`Succeeded`** at the bottom of the output.

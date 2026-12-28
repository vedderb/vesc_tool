#!/usr/bin/env bash
set -euo pipefail

# ==============================================================================
# Windows x86_64 Cross-Compilation Toolchain Installer for Ubuntu/Debian
# Installs: LLVM/Clang 21 + lld, xwin (MSVC CRT + Windows SDK),
#           Qt 6.12.0 Linux Host Tools, and Qt 6.12.0 Windows MSVC 2022 Target
# ==============================================================================

QT_VER="6.12.0"
LLVM_VER="21"
QT_HOST_DIR="/opt/qt-host"
QT_WIN_DIR="/opt/qt-win"
XWIN_DIR="/opt/xwin"
XWIN_CACHE_DIR="/opt/xwin-cache"

# Qt 6 addon modules required by VESC Tool
QT_MODULES=(
  qtserialport
  qt5compat
  qtshadertools
  qtlocation
  qtpositioning
  qtconnectivity
)

if [ "$EUID" -ne 0 ]; then
  echo "Please run with sudo: sudo $0"
  exit 1
fi

echo "=== 1. Installing Base System Dependencies ==="
apt-get update
apt-get install -y --no-install-recommends \
  ca-certificates \
  curl \
  git \
  gnupg \
  lsb-release \
  software-properties-common \
  build-essential \
  make \
  cmake \
  ninja-build \
  zip \
  unzip \
  p7zip-full \
  python3 \
  python3-pip \
  python3-venv \
  libgl1-mesa-dev \
  libxkbcommon-x11-0 \
  libdbus-1-3 \
  libfontconfig1 \
  nsis \
  osslsigncode \
  opensc \
  pkcs11-provider \
  openssl

# For simplysign to work
#curl -fsSL "http://repository.certum.pl/cevcsca2021.cer" | openssl x509 -inform DER -out /tmp/certum_ev_cs_2021_ca.pem
#mv /tmp/certum_ev_cs_2021_ca.pem /opt/proCertumSmartSign/certum_ev_cs_2021_ca.pem
#ln -s /usr/lib/x86_64-linux-gnu/libxml2.so.16 /opt/SimplySignDesktop/libxml2.so.2

echo "=== 2. Installing LLVM / Clang $LLVM_VER & LLD ==="
if ! command -v "clang++-$LLVM_VER" >/dev/null 2>&1; then
  curl -fsSL https://apt.llvm.org/llvm.sh -o /tmp/llvm.sh
  chmod +x /tmp/llvm.sh
  /tmp/llvm.sh "$LLVM_VER"
  rm -f /tmp/llvm.sh
fi
apt-get install -y "clang-$LLVM_VER" "lld-$LLVM_VER" "llvm-$LLVM_VER"

echo "=== 3. Installing aqtinstall (main) & xwin in Isolated Tools Env ==="
TOOLS_VENV="/opt/win64-build-tools"
python3 -m venv "$TOOLS_VENV"
"$TOOLS_VENV/bin/pip" install --upgrade pip
"$TOOLS_VENV/bin/pip" install "git+https://github.com/miurahr/aqtinstall.git"

# Download prebuilt xwin binary (avoids long Rust/cargo compile times)
XWIN_VER="0.10.0"
XWIN_ARCH="x86_64-unknown-linux-musl"
if [ ! -x "$TOOLS_VENV/bin/xwin" ]; then
  curl -fsSL "https://github.com/Jake-Shadle/xwin/releases/download/${XWIN_VER}/xwin-${XWIN_VER}-${XWIN_ARCH}.tar.gz" \
    -o /tmp/xwin.tar.gz
  tar -xzf /tmp/xwin.tar.gz -C /tmp
  mv "/tmp/xwin-${XWIN_VER}-${XWIN_ARCH}/xwin" "$TOOLS_VENV/bin/xwin"
  chmod +x "$TOOLS_VENV/bin/xwin"
  rm -rf /tmp/xwin.tar.gz "/tmp/xwin-${XWIN_VER}-${XWIN_ARCH}"
fi

echo "=== 4. Downloading & Extracting MSVC CRT + Windows SDK to $XWIN_DIR ==="
# Keep cache on the same filesystem as $XWIN_DIR to avoid EXDEV (Cross-device link) when /tmp is tmpfs
if [ ! -f "$XWIN_DIR/crt/include/type_traits" ] || [ ! -d "$XWIN_DIR/sdk" ]; then
  rm -rf "$XWIN_DIR" "$XWIN_CACHE_DIR"
  mkdir -p "$XWIN_DIR" "$XWIN_CACHE_DIR"
  "$TOOLS_VENV/bin/xwin" --accept-license --sdk-version 10.0.22621 --cache-dir "$XWIN_CACHE_DIR" splat --output "$XWIN_DIR"
  rm -rf "$XWIN_CACHE_DIR"
else
  echo "Skipping xwin splat ($XWIN_DIR already exists)."
fi

echo "=== 4b. Downloading the MSVC Runtime DLLs to $XWIN_DIR/redist ==="
# They go into the package, as a freshly installed Windows does not have them. xwin only gets what is needed to build.
if [ ! -f "$XWIN_DIR/redist/msvcp140.dll" ]; then
  mkdir -p "$XWIN_DIR/redist"
  python3 - "$XWIN_DIR/redist" << 'EOF_PY'
import io, json, os, re, sys, urllib.request, zipfile

def get(url):
    return urllib.request.urlopen(url, timeout=60).read()

channel = json.loads(get("https://aka.ms/vs/17/release/channel").decode("utf-8-sig"))
manifest = [i for i in channel["channelItems"] if i.get("type") == "Manifest"][0]["payloads"][0]["url"]
found = []
for p in json.loads(get(manifest).decode("utf-8-sig"))["packages"]:
    if re.fullmatch(r"Microsoft\.VC\.[\d.]+\.CRT\.Redist\.X64\.base", p["id"]):
        found.append(([int(n) for n in p["version"].split(".")], p["payloads"][0]["url"]))

version, url = max(found)
vsix = zipfile.ZipFile(io.BytesIO(get(url)))
for name in vsix.namelist():
    if re.search(r"/x64/Microsoft\.VC\d+\.CRT/[^/]+\.dll$", name, re.I):
        with open(os.path.join(sys.argv[1], os.path.basename(name)), "wb") as f:
            f.write(vsix.read(name))
print("Runtime DLLs", ".".join(map(str, version)))
EOF_PY
else
  echo "Skipping the runtime DLLs ($XWIN_DIR/redist already exists)."
fi

echo "=== 5. Installing Qt $QT_VER Linux Host Tools to $QT_HOST_DIR ==="
mkdir -p "$QT_HOST_DIR"
if [ ! -x "$QT_HOST_DIR/$QT_VER/gcc_64/bin/qmake6" ]; then
  "$TOOLS_VENV/bin/aqt" install-qt linux desktop "$QT_VER" linux_gcc_64 -O "$QT_HOST_DIR"
else
  echo "Skipping Qt host install ($QT_HOST_DIR/$QT_VER/gcc_64 already exists)."
fi

echo "=== 6. Installing Qt $QT_VER Windows Target (msvc2022_64) to $QT_WIN_DIR ==="
mkdir -p "$QT_WIN_DIR"
"$TOOLS_VENV/bin/aqt" install-qt windows desktop "$QT_VER" win64_msvc2022_64 \
  -O "$QT_WIN_DIR" \
  -m "${QT_MODULES[@]}"

# Install OpenSSL 3 runtime DLLs for Qt TLS backend
"$TOOLS_VENV/bin/aqt" install-tool windows desktop tools_opensslv3_x64 -O "$QT_WIN_DIR"

echo "=== 7. Fixing Permissions for Non-Root Builds ==="
chmod -R a+rX "$XWIN_DIR" "$QT_HOST_DIR" "$QT_WIN_DIR" "$TOOLS_VENV"
chown -R $USER "$QT_HOST_DIR"

echo "=============================================================================="
echo "Toolchain installation complete!"
echo "  LLVM/Clang : /usr/lib/llvm-$LLVM_VER/bin"
echo "  MSVC / SDK : $XWIN_DIR"
echo "  Qt Host    : $QT_HOST_DIR/$QT_VER/gcc_64"
echo "  Qt Windows : $QT_WIN_DIR/$QT_VER/msvc2022_64"
echo "=============================================================================="


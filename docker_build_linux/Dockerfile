FROM ubuntu:22.04
ENV DEBIAN_FRONTEND=noninteractive

# 1. Install build tools, OpenGL/X11/Wayland/USB/Bluetooth dev libraries, and Python
RUN apt-get update && apt-get install -y --no-install-recommends \
    sudo ca-certificates curl wget git build-essential pkg-config patchelf file desktop-file-utils \
    python3 python3-pip python3-venv python-is-python3 \
    libgl1-mesa-dev libglu1-mesa-dev libxkbcommon-dev libxkbcommon-x11-dev \
    libxcb-cursor0 libxcb-icccm4 libxcb-image0 libxcb-keysyms1 libxcb-render-util0 \
    libxcb-xinerama0 libxcb-xinput0 libxcb-shape0 libxcb-randr0 libxcb-glx0 libx11-xcb-dev \
    libfontconfig1-dev libfreetype6-dev libdbus-1-dev libudev-dev libusb-1.0-0-dev \
    libbluetooth-dev libasound2-dev libpulse-dev libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
    libnss3-dev libxcomposite-dev libxdamage-dev libxrandr-dev libxtst-dev libxcursor-dev libxi-dev \
    && rm -rf /var/lib/apt/lists/*

ENV LANG=C.UTF-8
ENV LC_ALL=C.UTF-8
ENV USER=builder
ENV APPIMAGE_EXTRACT_AND_RUN=1

# 2. Install Qt 6.12.0 (linux_gcc_64) to /opt/Qt using aqtinstall
RUN pip3 install --no-cache-dir aqtinstall && \
    aqt install-qt linux desktop 6.12.0 linux_gcc_64 -O /opt/Qt \
    -m qtlocation qtpositioning qtserialport qtmultimedia qtconnectivity qt5compat qtcharts qtshadertools

# 3. Create non-root builder user and clone repository
RUN useradd -m -s /bin/bash builder && echo "builder ALL=(ALL) NOPASSWD:ALL" >> /etc/sudoers

USER builder
WORKDIR /home/builder
RUN GH_HOST="github.com" && GH_USER="vedderb" && GH_REPO="vesc_tool.git" && \
    git clone --depth 1 "https://${GH_HOST}/${GH_USER}/${GH_REPO}" && \
    chown -R builder:builder /home/builder/vesc_tool

# 4. Make appimagetool executable inside the repo if present
WORKDIR /home/builder/vesc_tool/build_appimage
RUN chmod +x appimagetool-x86_64.AppImage 2>/dev/null || true

WORKDIR /home/builder/vesc_tool
CMD ["/bin/bash"]


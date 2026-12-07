FROM ubuntu:26.04
ENV DEBIAN_FRONTEND=noninteractive

# 1. Install base tools, GUI/XCB dependencies, locales, and stalonetray
RUN apt-get update && apt-get install -y --no-install-recommends \
    sudo ca-certificates curl wget git locales dbus-x11 pcscd libccid stalonetray \
    libgtk-3-0 libnss3 libxss1 libasound2t64 libxml2-16 libxslt1.1 libpulse-mainloop-glib0 \
    libgl1 libegl1 libxcomposite1 libxdamage1 libxrandr2 libxtst6 libxrender1 libxi6 libfreetype6 \
    libxkbcommon-x11-0 libxcb-cursor0 libxcb-icccm4 libxcb-image0 libxcb-keysyms1 \
    libxcb-render-util0 libxcb-xinerama0 libxcb-util1 libxcb-xinput0 libxcb-randr0 \
    libxcb-shape0 libxcb-sync1 libxcb-xfixes0 libxcb-shm0 libxcb-glx0 libx11-xcb1 libsm6 libice6 \
    && sed -i 's/# en_US.UTF-8 UTF-8/en_US.UTF-8 UTF-8/' /etc/locale.gen \
    && locale-gen \
    && rm -rf /var/lib/apt/lists/*

ENV LANG=en_US.UTF-8
ENV LC_ALL=en_US.UTF-8
ENV USER=builder

# 2. Create non-root builder user
RUN useradd -m -s /bin/bash builder && echo "builder ALL=(ALL) NOPASSWD:ALL" >> /etc/sudoers

# 3. Clone repository and install win64 cross-compilation toolchain
USER builder
WORKDIR /home/builder
RUN git clone --depth 1 https://github.com/vedderb/vesc_tool.git && \
    chown -R builder:builder /home/builder/vesc_tool
WORKDIR /home/builder/vesc_tool
RUN sudo USER=builder ./install_win64_toolchain.sh

# 4. Install SimplySign Desktop ONLY if SimplySignDesktop-*.bin is present in build context
COPY --chown=builder:builder SimplySignDesktop-*.bin* /tmp/
RUN if ls /tmp/SimplySignDesktop-*.bin 1>/dev/null 2>&1; then \
      BIN_FILE=$(ls /tmp/SimplySignDesktop-*.bin | head -n 1) && \
      chmod +x "$BIN_FILE" && \
      "$BIN_FILE" --noexec --target /tmp/ss-extract && \
      cd /tmp/ss-extract && yes yes | sudo ./zz_install_en builder && \
      cd /home/builder/vesc_tool && sudo rm -rf /tmp/SimplySignDesktop-*.bin /tmp/ss-extract && \
      sudo ln -sf /usr/lib/x86_64-linux-gnu/libxml2.so.16 /opt/SimplySignDesktop/libxml2.so.2 && \
      sudo mkdir -p /opt/proCertumSmartSign && \
      CERT_HOST="repository.certum.pl" && CERT_FILE="cevcsca2021.cer" && \
      sudo curl -fsSL "http://${CERT_HOST}/${CERT_FILE}" | \
      openssl x509 -inform DER -out /tmp/certum_ev_cs_2021_ca.pem && \
      sudo mv /tmp/certum_ev_cs_2021_ca.pem /opt/proCertumSmartSign/certum_ev_cs_2021_ca.pem; \
    else \
      echo "No SimplySignDesktop-*.bin found; skipping SimplySign installation (unsigned builds only)."; \
    fi

CMD ["/bin/bash"]

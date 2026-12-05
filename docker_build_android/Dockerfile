FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive
ENV HOME=/root

# Base build tools, OpenJDK 21, and Python for aqtinstall
RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates \
    curl \
    wget \
    git \
    unzip \
    zip \
    build-essential \
    cmake \
    ninja-build \
    pkg-config \
    openjdk-21-jdk \
    python3 \
    python3-pip \
    python3-venv \
    libgl1-mesa-dev \
    libxkbcommon-x11-0 \
    libglib2.0-0 \
    libdbus-1-3 \
    libfontconfig1 \
    && rm -rf /var/lib/apt/lists/*

ENV JAVA_HOME=/usr/lib/jvm/java-21-openjdk-amd64
ENV ANDROID_HOME=/root/Android/Sdk
ENV ANDROID_SDK_ROOT=${ANDROID_HOME}
ENV ANDROID_NDK_HOST=linux-x86_64
ENV ANDROID_NDK_PLATFORM=android-28
ENV ANDROID_NDK_ROOT=${ANDROID_HOME}/ndk/27.2.12479018
ENV PATH=${PATH}:${ANDROID_HOME}/cmdline-tools/latest/bin:${ANDROID_HOME}/platform-tools:${JAVA_HOME}/bin

RUN mkdir -p ${ANDROID_HOME}/cmdline-tools && \
    wget -q "https://dl.google.com/android/repository/commandlinetools-linux-11076708_latest.zip" -O /tmp/cmdline-tools.zip && \
    unzip -q /tmp/cmdline-tools.zip -d ${ANDROID_HOME}/cmdline-tools && \
    mv ${ANDROID_HOME}/cmdline-tools/cmdline-tools ${ANDROID_HOME}/cmdline-tools/latest && \
    rm /tmp/cmdline-tools.zip && \
    yes | sdkmanager --licenses > /dev/null && \
    sdkmanager \
        "platform-tools" \
        "platforms;android-28" \
        "platforms;android-35" \
        "platforms;android-36" \
        "build-tools;35.0.0" \
        "build-tools;36.0.0" \
        "ndk;27.2.12479018"

# Install Qt 6.12.0 (host linux_gcc_64 for androiddeployqt + android_arm64_v8a + android_armv7)
RUN pip3 install --no-cache-dir --break-system-packages aqtinstall && \
    aqt install-qt linux desktop 6.12.0 linux_gcc_64 -O /opt/Qt -m all && \
    aqt install-qt all_os android 6.12.0 android_arm64_v8a -O /opt/Qt -m all && \
    aqt install-qt all_os android 6.12.0 android_armv7 -O /opt/Qt -m all

RUN ln -s /opt/Qt/6.12.0/linux_gcc_64 /opt/Qt/6.12.0/gcc_64

WORKDIR /workspace


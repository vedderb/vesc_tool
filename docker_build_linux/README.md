# Linux x86_64 AppImage Build Setup (Docker)

This guide outlines how to set up Docker on Ubuntu, build a container with Qt, and compile the Vesc Tool Linux AppImage (`x86_64`).

---

## 1. Install Docker Engine on Ubuntu

Remove conflicting packages, add Docker's official `apt` repository, and install the Docker Engine components. Refer to the official [Docker Documentation](https://docker.com) for detailed setup and post-installation steps.

---

## 2. Build the Docker Image (`vesc-linux-builder:ready`)

From the `docker_build_linux` directory, build the container image:
```bash
docker build -t vesc-linux-builder:ready .
```

---

## 3. Compile & Package the Linux AppImage

Run the build script to compile and package the application:
```bash
chmod +x ./build_linux_docker.sh
./build_linux_docker.sh [branch_or_tag] [--original]
```

The resulting `VESC_Tool-x86_64.AppImage` will be generated in the `docker_build_linux` directory.


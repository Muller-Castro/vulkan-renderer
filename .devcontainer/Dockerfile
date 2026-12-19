# Dev container image for vulkan-renderer: C++20 toolchain, CMake/Ninja, Vulkan
# headers + validation layers, lavapipe (software Vulkan), DXC, GLFW build deps,
# and pre-commit.
FROM mcr.microsoft.com/devcontainers/base:ubuntu-24.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    clang \
    cmake \
    ninja-build \
    pkg-config \
    git \
    curl \
    ca-certificates \
    libvulkan-dev \
    vulkan-tools \
    vulkan-validationlayers \
    mesa-vulkan-drivers \
    glslang-tools \
    spirv-tools \
    libwayland-dev \
    wayland-protocols \
    libxkbcommon-dev \
    libx11-dev \
    libxrandr-dev \
    libxinerama-dev \
    libxcursor-dev \
    libxi-dev \
    libxxf86vm-dev \
    python3 \
    python3-pip \
    && rm -rf /var/lib/apt/lists/*

# DXC (HLSL -> SPIR-V), pinned official Linux release.
ARG DXC_VERSION=1.10.2611
ARG DXC_TARBALL=linux_dxc_2026_11_25.x86_x64.tar.gz
RUN curl -fsSL "https://github.com/microsoft/DirectXShaderCompiler/releases/download/v${DXC_VERSION}/${DXC_TARBALL}" \
        -o /tmp/dxc.tar.gz \
    && mkdir -p /opt/dxc \
    && tar -xzf /tmp/dxc.tar.gz -C /opt/dxc --strip-components=1 \
    && ln -s /opt/dxc/bin/dxc /usr/local/bin/dxc \
    && echo "/opt/dxc/lib" > /etc/ld.so.conf.d/dxc.conf \
    && ldconfig \
    && rm -f /tmp/dxc.tar.gz

# pre-commit for the repository's git hooks.
RUN python3 -m pip install --no-cache-dir --break-system-packages pre-commit

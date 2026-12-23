# syntax=docker/dockerfile:1.4
# Reproducible build and runtime image for vulkan-renderer.
#
# Multi-stage build: the builder image compiles the renderer, runs unit tests and a
# software-Vulkan (lavapipe) headless smoke test; the runtime image ships only the
# binary, shaders, assets and the Vulkan/lavapipe runtime.
#
# Build:
#   docker build -t vulkan-renderer .
#
# Headless run (works without a GPU; software Vulkan correctness only):
#   docker run --rm vulkan-renderer --headless --screenshot /tmp/out.png --frames 3
#
# GPU run on Linux hosts:
#   AMD/Intel (Mesa in the image talks to the DRM render node):
#     docker run --rm --device /dev/dri --group-add render vulkan-renderer ...
#   NVIDIA (needs nvidia-container-toolkit / CDI on the host):
#     docker run --rm --device nvidia.com/gpu=all \
#         -e NVIDIA_DRIVER_CAPABILITIES=graphics,utility,compute vulkan-renderer ...

FROM ubuntu:24.04 AS builder

ENV DEBIAN_FRONTEND=noninteractive

# Build toolchain, Vulkan headers/loader, validation layers, lavapipe and GLFW's
# X11/Wayland build dependencies.
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    clang \
    cmake \
    ninja-build \
    pkg-config \
    git \
    ca-certificates \
    curl \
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

WORKDIR /src
COPY . .

RUN cmake --preset linux-release \
    && cmake --build --preset linux-release \
    && ctest --test-dir build --output-on-failure \
    && VK_ICD_FILENAMES="$(ls /usr/share/vulkan/icd.d/lvp_icd*.json | head -n1)" \
       ./build/vulkan_renderer --headless --screenshot /tmp/smoke.png --frames 2

# Runtime stage - minimal Ubuntu with Vulkan loader + software Vulkan (lavapipe).
FROM ubuntu:24.04 AS runtime

ENV DEBIAN_FRONTEND=noninteractive

# libegl1 is loaded by NVIDIA's Vulkan ICD (libGLX_nvidia) during initialization, even for
# headless runs; without it the NVIDIA ICD fails to initialize and Vulkan falls back to lavapipe.
RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates \
    libegl1 \
    libvulkan1 \
    mesa-vulkan-drivers \
    libx11-6 \
    libxrandr2 \
    libxinerama1 \
    libxcursor1 \
    libxi6 \
    libxxf86vm1 \
    libxkbcommon0 \
    libwayland-client0 \
    libwayland-egl1 \
    && rm -rf /var/lib/apt/lists/*

# The base image already uses UID 1000 for its default "ubuntu" user, so let useradd pick
# the next free UID/GID for the non-root renderer account.
RUN useradd -m -s /bin/bash renderer \
    && mkdir -p /usr/local/share/vulkan-renderer \
    && chown -R renderer:renderer /usr/local/share/vulkan-renderer

COPY --from=builder /src/build/vulkan_renderer /usr/local/bin/vulkan_renderer
COPY --from=builder /src/assets /usr/local/share/vulkan-renderer/assets
COPY --from=builder /src/shaders/compiled /usr/local/share/vulkan-renderer/shaders/compiled
COPY --from=builder /src/LICENSE /usr/local/share/vulkan-renderer/LICENSE

# The binary resolves shaders/assets relative to VR_DATA_DIR when set.
ENV VR_DATA_DIR=/usr/local/share/vulkan-renderer
ENV PATH="/usr/local/bin:${PATH}"
ENV HOME="/home/renderer"

USER renderer
WORKDIR /home/renderer

ENTRYPOINT ["/usr/local/bin/vulkan_renderer"]
CMD ["--help"]

LABEL org.opencontainers.image.title="vulkan-renderer"
LABEL org.opencontainers.image.description="C++20 / Vulkan 1.3 real-time renderer"

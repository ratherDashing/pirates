# Build environment for the native Linux port. Ubuntu 24.04 (glibc 2.39) so the binary runs on SteamOS.
FROM ubuntu:24.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
      ca-certificates curl gnupg git build-essential cmake ninja-build pkg-config python3 python3-pip \
      nasm flex bison autoconf automake libtool gettext glslang-tools spirv-headers libvulkan-dev \
      libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxfixes-dev libxss-dev libxtst-dev \
      libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev libpulse-dev libasound2-dev \
      libpipewire-0.3-dev libudev-dev libdbus-1-dev libdrm-dev libgbm-dev libegl-dev libgl-dev libibus-1.0-dev \
      wine64-tools squashfs-tools file gdb xz-utils p7zip-full \
    && curl -fsSL https://apt.llvm.org/llvm-snapshot.gpg.key | gpg --dearmor -o /usr/share/keyrings/llvm.gpg \
    && echo "deb [signed-by=/usr/share/keyrings/llvm.gpg] http://apt.llvm.org/noble/ llvm-toolchain-noble-20 main" > /etc/apt/sources.list.d/llvm.list \
    && apt-get update && apt-get install -y --no-install-recommends clang-20 lld-20 llvm-20 \
    && pip3 install --break-system-packages meson \
    && rm -rf /var/lib/apt/lists/* \
    && for t in clang clang++ lld ld.lld llvm-ar llvm-ranlib; do ln -sf /usr/bin/$t-20 /usr/local/bin/$t; done
ENV PREFIX=/opt/deps PKG_CONFIG_PATH=/opt/deps/lib/pkgconfig:/opt/deps/lib/x86_64-linux-gnu/pkgconfig

# SDL3: window, input, audio device. Shared: DXVK and the game must use the same copy.
RUN git clone --depth 1 -b release-3.4.22 https://github.com/libsdl-org/SDL /tmp/SDL \
    && cmake -S /tmp/SDL -B /tmp/SDL/b -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$PREFIX \
       -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF \
    && cmake --build /tmp/SDL/b && cmake --install /tmp/SDL/b && rm -rf /tmp/SDL

# DXVK, native: Direct3D 9 on Vulkan as libdxvk_d3d9.so, with its Windows-type headers.
RUN git clone --depth 1 -b v3.1.1 --recurse-submodules --shallow-submodules https://github.com/doitsujin/dxvk /tmp/dxvk \
    && cd /tmp/dxvk && meson setup b --buildtype=release --prefix=$PREFIX --libdir=lib \
       -Dnative_sdl3=enabled -Dnative_sdl2=disabled -Dnative_glfw=disabled -Denable_d3d8=false -Denable_d3d10=false -Denable_d3d11=false -Denable_dxgi=false \
    && ninja -C b install && rm -rf /tmp/dxvk

# FFmpeg, only what Bink needs.
RUN git clone --depth 1 -b n7.1.1 https://github.com/FFmpeg/FFmpeg /tmp/ffmpeg \
    && cd /tmp/ffmpeg && ./configure --prefix=$PREFIX --disable-everything --disable-programs --disable-doc \
       --disable-network --disable-autodetect --enable-pic --enable-static --disable-shared \
       --enable-decoder=bink,binkaudio_rdft,binkaudio_dct --enable-demuxer=bink --enable-protocol=file \
       --enable-swscale --enable-swresample \
    && make -j$(nproc) && make install && rm -rf /tmp/ffmpeg

# Wine's Windows SDK headers (headers only: nothing of Wine is linked or run).
RUN apt-get update && apt-get install -y --no-install-recommends libwine-dev && rm -rf /var/lib/apt/lists/*
# vkd3d-shader: the HLSL compiler behind D3DXCompileShader and the .fx effects.
RUN apt-get update && apt-get install -y --no-install-recommends libjson-perl && rm -rf /var/lib/apt/lists/* \
    && git clone --depth 1 -b vkd3d-2.2 https://gitlab.winehq.org/wine/vkd3d.git /tmp/vkd3d \
    && cd /tmp/vkd3d && ./autogen.sh && ./configure WIDL=/usr/bin/widl-stable --prefix=$PREFIX --disable-tests --disable-demos --disable-doc \
       --enable-static --disable-shared --with-pic CFLAGS="-O2 -fPIC" \
    && make -j$(nproc) && make install \
    && rm -rf /tmp/vkd3d

# AddressSanitizer's runtime, for -DPIRATES_ASAN=ON.
RUN apt-get update && apt-get install -y --no-install-recommends libclang-rt-20-dev && rm -rf /var/lib/apt/lists/*
WORKDIR /work

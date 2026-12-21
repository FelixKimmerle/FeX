#!/bin/sh
# Build dependencies inside manylinux_2_28_x86_64 (AlmaLinux 8). SDL opens X11, Wayland and libdecor at
# run time, FeX the Vulkan loader: none of them becomes a dependency of the binaries.
set -eu

dnf install -y --enablerepo=powertools \
    unzip \
    libX11-devel libXext-devel libXrandr-devel libXcursor-devel libXi-devel libXScrnSaver-devel \
    libXtst-devel libxkbcommon-devel wayland-devel wayland-protocols-devel mesa-libEGL-devel \
    cairo-devel pango-devel dbus-devel

# Shader compiler: EPEL's glslang, else built from source.
if ! { dnf install -y epel-release && dnf install -y glslang; }; then
    git clone --depth 1 --branch 14.3.0 https://github.com/KhronosGroup/glslang /tmp/glslang
    cmake -S /tmp/glslang -B /tmp/glslang/build -DCMAKE_BUILD_TYPE=Release -DENABLE_OPT=OFF \
        -DGLSLANG_TESTS=OFF -DENABLE_GLSLANG_BINARIES=ON -DCMAKE_INSTALL_PREFIX=/usr/local
    cmake --build /tmp/glslang/build --target install -j "$(nproc)"
fi

# libdecor draws the window decorations on GNOME. AlmaLinux 8 has no package for it.
export PATH="/opt/python/cp312-cp312/bin:$PATH"
python -m pip install --quiet meson ninja
curl -sSfL --retry 6 --retry-delay 20 \
    https://gitlab.freedesktop.org/libdecor/libdecor/-/archive/0.2.2/libdecor-0.2.2.tar.gz | tar xz -C /tmp
meson setup /tmp/libdecor-0.2.2/build /tmp/libdecor-0.2.2 \
    -Ddemo=false -Dgtk=disabled --prefix=/usr --libdir=lib64 --buildtype=release
ninja -C /tmp/libdecor-0.2.2/build install

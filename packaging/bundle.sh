#!/bin/sh
# Collects a release build into the folder $1, e.g. "sh packaging/bundle.sh fex-linux-x86_64".
set -eu

out=$1
exe=""
if [ -f build/release/fex.exe ]; then
    exe=".exe"
fi
mkdir -p "$out/licenses"
cp "build/release/fex$exe" "build/release/fex_gui$exe" README.md LICENSE "$out/"
for dep in dejavu-fonts imgui SDL3 stb volk Vulkan-Headers; do
    for file in build/_deps/src/"$dep"-*/LICENSE*; do
        if [ -f "$file" ]; then
            cp "$file" "$out/licenses/$dep-$(basename "$file")"
        fi
    done
done

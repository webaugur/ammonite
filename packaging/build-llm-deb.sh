#!/usr/bin/env bash
# Build the optional ammonite-llm .deb (Architecture: amd64): llama.cpp with the
# Vulkan backend, a NUMA-pinning launcher, a model fetcher and a systemd unit.
# It is NOT a dependency of ammonite-desktop; install it on demand:
#   sudo apt install ammonite-llm
# CPU flags target Ivy Bridge (AVX, F16C; no AVX2/FMA) as in the old Thumper ISO.
# If glslc or spirv-headers are not installed, they are unpacked into the work
# directory with apt-get download, so no root is needed.
# Usage: packaging/build-llm-deb.sh [outdir]   (default: packaging/out)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$REPO/packaging/out}"
PKG=ammonite-llm
DEBVER="${AMMONITE_DEBVER:-0.1.0-1}"
SRC="$REPO/packaging/ammonite-llm"
WORK="${AMMONITE_LLM_WORK:-$REPO/packaging/out/ammonite-llm-work}"
ROOT="$WORK/root"
LLAMA_TAG=b13019
LLAMA_COMMIT=7f6ead10de4fdc3ddd5028db4de6d1dd3d8694b2
LLAMA_SRC="${LLAMA_SRC:-$HOME/Documents/Grok_Automation/llm-asm-thumper/server-iso/cache/llama.cpp}"
JOBS="${JOBS:-$(sed -n 's/.*-j *\([0-9]*\).*/\1/p' <<<"${MAKEFLAGS:-}")}"
JOBS="${JOBS:-2}"
mkdir -p "$WORK" "$OUT"

if ! git -C "$LLAMA_SRC" cat-file -e "$LLAMA_COMMIT^{commit}" 2>/dev/null; then
  LLAMA_SRC="$WORK/llama.cpp.git"
  [[ -d $LLAMA_SRC ]] || git clone -q --depth 1 --branch "$LLAMA_TAG" https://github.com/ggml-org/llama.cpp "$LLAMA_SRC"
fi
[[ $(git -C "$LLAMA_SRC" rev-parse "$LLAMA_COMMIT^{commit}") == "$LLAMA_COMMIT" ]]
TREE="$WORK/src-$LLAMA_COMMIT"
if [[ ! -f $TREE/CMakeLists.txt ]]; then
  mkdir -p "$TREE"
  git -C "$LLAMA_SRC" archive "$LLAMA_COMMIT" | tar -x -C "$TREE"
fi

VK=()
if ! command -v glslc >/dev/null || [[ ! -d /usr/share/cmake/SPIRV-Headers ]]; then
  P="$WORK/vktools"
  if [[ ! -x $P/glslc ]]; then
    mkdir -p "$P/debs"
    (cd "$P/debs" && apt-get download glslc libshaderc1 spirv-headers)
    for d in "$P"/debs/*.deb; do dpkg-deb -x "$d" "$P"; done
    printf '#!/bin/sh\nLD_LIBRARY_PATH=%s/usr/lib/x86_64-linux-gnu exec %s/usr/bin/glslc "$@"\n' "$P" "$P" > "$P/glslc"
    chmod +x "$P/glslc"
  fi
  VK=(-DVulkan_GLSLC_EXECUTABLE="$P/glslc" -DCMAKE_PREFIX_PATH="$P/usr")
fi

B="$WORK/build"
GEN=()
command -v ninja >/dev/null && GEN=(-G Ninja)
cmake -S "$TREE" -B "$B" "${GEN[@]}" "${VK[@]}" \
  -DCMAKE_BUILD_TYPE=Release -DGGML_VULKAN=ON \
  -DGGML_NATIVE=OFF -DGGML_SSE42=ON -DGGML_AVX=ON -DGGML_F16C=ON \
  -DGGML_AVX2=OFF -DGGML_FMA=OFF -DGGML_AVX512=OFF -DGGML_BMI2=OFF \
  -DLLAMA_OPENSSL=OFF -DLLAMA_USE_PREBUILT_UI=OFF -DLLAMA_BUILD_IS_DEV=OFF \
  -DLLAMA_BUILD_TESTS=OFF -DLLAMA_BUILD_EXAMPLES=OFF -DLLAMA_BUILD_SERVER=ON \
  -DBUILD_SHARED_LIBS=ON -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON -DCMAKE_INSTALL_RPATH='$ORIGIN' \
  > "$WORK/cmake.log" 2>&1 || { tail -40 "$WORK/cmake.log"; exit 1; }
cmake --build "$B" -j "$JOBS" --target llama-server llama-cli > "$WORK/build.log" 2>&1 \
  || { grep -m5 -A5 -E 'error|FAILED' "$WORK/build.log" || true; tail -20 "$WORK/build.log"; exit 1; }

rm -rf "$ROOT"
BIN="$ROOT/usr/lib/$PKG/bin"
mkdir -p "$ROOT/DEBIAN" "$BIN" "$ROOT/usr/share/doc/$PKG"
cp "$B/bin/llama-server" "$B/bin/llama-cli" "$BIN/"
cp -P "$B"/bin/*.so* "$BIN/"
find "$BIN" -type f -exec strip --strip-unneeded {} +
chmod 755 "$BIN"/*

install -D -m 755 "$SRC/llama-numa-launch" "$ROOT/usr/sbin/llama-numa-launch"
install -D -m 755 "$SRC/ammonite-llm-fetch-model" "$ROOT/usr/sbin/ammonite-llm-fetch-model"
install -D -m 644 "$SRC/ammonite-llm.service" "$ROOT/usr/lib/systemd/system/ammonite-llm.service"
install -D -m 644 "$SRC/ammonite-llm.default" "$ROOT/etc/default/ammonite-llm"
install -D -m 644 "$SRC/ammonite-llm-restricted.sources" "$ROOT/etc/apt/sources.list.d/ammonite-llm-restricted.sources"
printf '/etc/default/ammonite-llm\n/etc/apt/sources.list.d/ammonite-llm-restricted.sources\n' > "$ROOT/DEBIAN/conffiles"
install -m 755 "$SRC/postinst" "$SRC/prerm" "$SRC/postrm" "$ROOT/DEBIAN/"
install -m 644 "$SRC/README.md" "$ROOT/usr/share/doc/$PKG/README.md"
echo "llama.cpp $LLAMA_TAG $LLAMA_COMMIT backend=vulkan" > "$ROOT/usr/share/doc/$PKG/BUILDINFO"
cat > "$ROOT/usr/share/doc/$PKG/copyright" <<EOF
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: ammonite-llm

Files: *
Copyright: 2026 David L Norris <dave@webaugur.com>
License: GPL-3+

Files: usr/lib/ammonite-llm/*
Copyright: 2023-2026 The ggml authors
License: MIT
$(sed 's/^$/./; s/^/ /' "$TREE/LICENSE")
EOF

mkdir -p "$WORK/shlibs/debian"
echo "Source: $PKG" > "$WORK/shlibs/debian/control"
SHLIBS=$(cd "$WORK/shlibs" && dpkg-shlibdeps -O -l"$BIN" $(find "$BIN" -type f) 2>/dev/null | sed -n 's/^shlibs:Depends=//p')
[[ $SHLIBS == *libvulkan1* ]] || { echo "unexpected shlibs: $SHLIBS" >&2; exit 1; }

find "$ROOT" -type d -exec chmod 755 {} +
SIZE=$(du -sk "$ROOT/usr" "$ROOT/etc" | awk '{s+=$1} END {print s}')
cat > "$ROOT/DEBIAN/control" <<EOF
Package: $PKG
Version: $DEBVER
Architecture: amd64
Maintainer: David L Norris <dave@webaugur.com>
Installed-Size: $SIZE
Depends: $SHLIBS, numactl, rsync, openssh-client, curl, ca-certificates, passwd, util-linux
Recommends: mesa-vulkan-drivers
Suggests: nvidia-driver-580 | nvidia-driver-580-server
Section: misc
Priority: optional
Homepage: https://github.com/webaugur/ammonite
Description: local LLM server for Ammonite (llama.cpp with Vulkan)
 Optional llama.cpp server that offers an OpenAI-compatible API on port 8080.
 The Vulkan backend runs on NVIDIA and AMD GPUs. The launcher picks the GPU
 with the most memory and pins the server to its NUMA node.
 .
 Run "sudo ammonite-llm-fetch-model" to copy the default Qwen3-8B model over
 the LAN or download it. Settings are in /etc/default/ammonite-llm. This
 package also enables Ubuntu's restricted component for the NVIDIA driver.
EOF

DEB="$OUT/${PKG}_${DEBVER}_amd64.deb"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$REPO" log -1 --format=%ct)}" \
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$DEB" >/dev/null
echo "Built: $DEB"

#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OBS_APP="${OBS_APP:-/Applications/OBS.app}"
OBS_FW="${OBS_APP}/Contents/Frameworks"
LIBOBS_INC="${ROOT}/third_party/obs-studio/libobs"
OUT_DIR="${ROOT}/dist/obs-beatify.plugin"
BUILD_DIR="${ROOT}/build/macos-plugin"
ARCH="$(uname -m)"

if [[ ! -d "${OBS_FW}/libobs.framework" ]]; then
  echo "OBS not found at ${OBS_APP}" >&2
  exit 1
fi

if [[ ! -f "${LIBOBS_INC}/obs-module.h" ]]; then
  echo "Missing OBS headers. Expected: ${LIBOBS_INC}" >&2
  exit 1
fi

mkdir -p "${BUILD_DIR}" \
  "${OUT_DIR}/Contents/MacOS" \
  "${OUT_DIR}/Contents/Resources/locale"

CXXFLAGS=(
  -std=c++17
  -O2
  -fPIC
  -Wall
  -Wno-unused-parameter
  -arch "${ARCH}"
  -I "${ROOT}/src"
  -I "${LIBOBS_INC}"
  -I "${ROOT}/third_party/simde"
  -I "${ROOT}/third_party"
  -F "${OBS_FW}"
  -DBEATIFY_WITH_CPU=1
  -DBEATIFY_WITH_METAL=1
)

OBJCFLAGS=(
  "${CXXFLAGS[@]}"
  -fobjc-arc
  -x objective-c++
)

CORE_SRCS=(
  "${ROOT}/src/core/beauty_pipeline.cpp"
  "${ROOT}/src/backends/factory.cpp"
  "${ROOT}/src/backends/cpu/cpu_backend.cpp"
  "${ROOT}/src/backends/cpu/cpu_importer.cpp"
  "${ROOT}/src/backends/metal/metal_backend.cpp"
)

PLUGIN_SRCS=(
  "${ROOT}/src/plugin-main.cpp"
  "${ROOT}/src/obs/beatify-filter.cpp"
)

OBJS=()
for src in "${CORE_SRCS[@]}" "${PLUGIN_SRCS[@]}"; do
  obj="${BUILD_DIR}/$(basename "${src}" .cpp).o"
  echo "CXX $(basename "${src}")"
  clang++ "${CXXFLAGS[@]}" -c "${src}" -o "${obj}"
  OBJS+=("${obj}")
done

# Vision 关键点（Objective-C++）
VISION_SRC="${ROOT}/src/backends/metal/vision_landmarks.mm"
VISION_OBJ="${BUILD_DIR}/vision_landmarks.o"
echo "OBJCXX vision_landmarks.mm"
clang++ "${OBJCFLAGS[@]}" -c "${VISION_SRC}" -o "${VISION_OBJ}"
OBJS+=("${VISION_OBJ}")

BIN="${OUT_DIR}/Contents/MacOS/obs-beatify"
echo "LINK obs-beatify"
clang++ -bundle \
  -arch "${ARCH}" \
  -fobjc-arc \
  -F "${OBS_FW}" \
  -framework libobs \
  -framework Foundation \
  -framework Vision \
  -framework CoreVideo \
  -framework CoreMedia \
  -Wl,-rpath,"@executable_path/../Frameworks" \
  -Wl,-rpath,"${OBS_FW}" \
  -o "${BIN}" \
  "${OBJS[@]}"

cat > "${OUT_DIR}/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleExecutable</key>
  <string>obs-beatify</string>
  <key>CFBundleIdentifier</key>
  <string>com.beatify.obs-beatify</string>
  <key>CFBundleName</key>
  <string>obs-beatify</string>
  <key>CFBundlePackageType</key>
  <string>BNDL</string>
  <key>CFBundleShortVersionString</key>
  <string>0.1.0</string>
  <key>CFBundleVersion</key>
  <string>0.1.0</string>
  <key>CFBundleSupportedPlatforms</key>
  <array>
    <string>MacOSX</string>
  </array>
  <key>LSMinimumSystemVersion</key>
  <string>10.15</string>
</dict>
</plist>
PLIST

cp "${ROOT}/data/beautify.effect" "${OUT_DIR}/Contents/Resources/"
cp "${ROOT}/data/locale/"*.ini "${OUT_DIR}/Contents/Resources/locale/"

INSTALL_DIR="${HOME}/Library/Application Support/obs-studio/plugins"
mkdir -p "${INSTALL_DIR}"
rm -rf "${INSTALL_DIR}/obs-beatify.plugin"
cp -R "${OUT_DIR}" "${INSTALL_DIR}/obs-beatify.plugin"

echo
echo "Built: ${OUT_DIR}"
echo "Installed: ${INSTALL_DIR}/obs-beatify.plugin"
file "${BIN}"
otool -L "${BIN}" | head -20
echo
echo "Restart OBS → 滤镜「美颜」→ 勾选「是否显示关键点 (Vision)」"

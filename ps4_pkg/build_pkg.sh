#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build-ps4"
PKG_STAGING="${BUILD_DIR}/pkg_staging"
OO_TOOLCHAIN="${OO_PS4_TOOLCHAIN:-/opt/OpenOrbis/PS4Toolchain}"
BIN_DIR="${OO_TOOLCHAIN}/bin/linux"

# The package's version is the project's (CMakeLists.txt): 1.14 -> 01.14
PKG_VERSION="$(sed -n 's/^project(CaveOrbis VERSION \([0-9]*\)\.\([0-9]*\).*/\1 \2/p' "${ROOT_DIR}/CMakeLists.txt" | awk '{printf "%02d.%02d", $1, $2}')"
echo "[CaveOrbis] Building PS4 ELF ${PKG_VERSION}..."
cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" -G Ninja \
    -DBUILD_PS4=ON \
    -DCMAKE_TOOLCHAIN_FILE="${ROOT_DIR}/cmake/ps4-openorbis.cmake"
cmake --build "${BUILD_DIR}" --parallel

echo "[CaveOrbis] Staging .pkg layout..."
rm -rf "${PKG_STAGING}"
mkdir -p "${PKG_STAGING}/sce_sys/about" \
         "${PKG_STAGING}/sce_module" \
         "${PKG_STAGING}/assets/shaders"

# 1. Convert ELF -> eboot.bin (FSELF)
"${BIN_DIR}/create-fself" \
    -in="${BUILD_DIR}/CaveOrbis.elf" \
    --out="${BUILD_DIR}/CaveOrbis.oelf" \
    --eboot="${PKG_STAGING}/eboot.bin" \
    --paid=0x3800000000000011

# 2. Copy OpenOrbis runtime PRXs
cp "${OO_TOOLCHAIN}/src/modules/libc.prx" "${PKG_STAGING}/sce_module/libc.prx" || true
cp "${OO_TOOLCHAIN}/src/modules/libSceFios2.prx" "${PKG_STAGING}/sce_module/libSceFios2.prx" || true

# 3. Assets, shaders, and sce_sys
cp -r "${ROOT_DIR}/shaders/"* "${PKG_STAGING}/assets/shaders/"
if [ -f "${OO_TOOLCHAIN}/samples/hello_world/sce_sys/about/right.sprx" ]; then
    cp "${OO_TOOLCHAIN}/samples/hello_world/sce_sys/about/right.sprx" "${PKG_STAGING}/sce_sys/about/right.sprx"
fi
if [ -f "${ROOT_DIR}/ps4_pkg/sce_sys/icon0.png" ]; then
    cp "${ROOT_DIR}/ps4_pkg/sce_sys/icon0.png" "${PKG_STAGING}/sce_sys/icon0.png"
fi

# 4. Generate param.sfo (must include DOWNLOAD_DATA_SIZE and SYSTEM_VER for PS4 installer)
"${BIN_DIR}/PkgTool.Core" sfo_new "${PKG_STAGING}/sce_sys/param.sfo"
"${BIN_DIR}/PkgTool.Core" sfo_setentry "${PKG_STAGING}/sce_sys/param.sfo" APP_TYPE --type Integer --maxsize 4 --value 1
"${BIN_DIR}/PkgTool.Core" sfo_setentry "${PKG_STAGING}/sce_sys/param.sfo" APP_VER --type Utf8 --maxsize 8 --value "${PKG_VERSION}"
"${BIN_DIR}/PkgTool.Core" sfo_setentry "${PKG_STAGING}/sce_sys/param.sfo" ATTRIBUTE --type Integer --maxsize 4 --value 0
"${BIN_DIR}/PkgTool.Core" sfo_setentry "${PKG_STAGING}/sce_sys/param.sfo" CATEGORY --type Utf8 --maxsize 4 --value "gd"
"${BIN_DIR}/PkgTool.Core" sfo_setentry "${PKG_STAGING}/sce_sys/param.sfo" CONTENT_ID --type Utf8 --maxsize 48 --value "IV0000-CAVE00001_00-CAVEORBIS0000001"
"${BIN_DIR}/PkgTool.Core" sfo_setentry "${PKG_STAGING}/sce_sys/param.sfo" DOWNLOAD_DATA_SIZE --type Integer --maxsize 4 --value 0
"${BIN_DIR}/PkgTool.Core" sfo_setentry "${PKG_STAGING}/sce_sys/param.sfo" SYSTEM_VER --type Integer --maxsize 4 --value 0
"${BIN_DIR}/PkgTool.Core" sfo_setentry "${PKG_STAGING}/sce_sys/param.sfo" TITLE --type Utf8 --maxsize 128 --value "CaveOrbis"
"${BIN_DIR}/PkgTool.Core" sfo_setentry "${PKG_STAGING}/sce_sys/param.sfo" TITLE_ID --type Utf8 --maxsize 12 --value "CAVE00001"
"${BIN_DIR}/PkgTool.Core" sfo_setentry "${PKG_STAGING}/sce_sys/param.sfo" VERSION --type Utf8 --maxsize 8 --value "${PKG_VERSION}"

# 5. Generate GP4 (relative to PKG_STAGING) and build CaveOrbis.pkg
(
    cd "${PKG_STAGING}"
    "${BIN_DIR}/create-gp4" \
        -out "${PKG_STAGING}/CaveOrbis.gp4" \
        -content-id="IV0000-CAVE00001_00-CAVEORBIS0000001" \
        -files "$(find . -type f ! -name 'CaveOrbis.gp4' | sed 's|^\./||g' | tr '\n' ' ')"
    sed -i 's|<dir targ_name="assets">|<dir targ_name="assets"><dir targ_name="shaders" />|' "${PKG_STAGING}/CaveOrbis.gp4"
)

"${BIN_DIR}/PkgTool.Core" pkg_build "${PKG_STAGING}/CaveOrbis.gp4" "${BUILD_DIR}"
mv -f "${BUILD_DIR}/IV0000-CAVE00001_00-CAVEORBIS0000001.pkg" "${BUILD_DIR}/CaveOrbis.pkg"
echo "[CaveOrbis] Built ${BUILD_DIR}/CaveOrbis.pkg successfully."

#!/bin/sh
# author: nasr
# builds static freetype + harfbuzz from pinned upstream sources, so release builds link them into
# the binary instead of needing shared libraries on the user's machine. used by compile.sh
# (linux), build_macos.sh (macos) and build.bat's mingw toolchain (msys2).
#
#   scripts/deps.sh <prefix> [extra cmake args...]
#
# CC / CXX pick the compiler, extra args are passed to both cmake configures (a toolchain file,
# CMAKE_OSX_ARCHITECTURES="arm64;x86_64", ...). needs cmake, ninja (or make), curl and tar.
# result: <prefix>/lib/libfreetype.a, <prefix>/lib/libharfbuzz.a, <prefix>/include/{freetype2,harfbuzz}
set -e

FREETYPE_VERSION=2.13.3
HARFBUZZ_VERSION=10.1.0
FREETYPE_URL="https://download.savannah.gnu.org/releases/freetype/freetype-${FREETYPE_VERSION}.tar.xz"
HARFBUZZ_URL="https://github.com/harfbuzz/harfbuzz/releases/download/${HARFBUZZ_VERSION}/harfbuzz-${HARFBUZZ_VERSION}.tar.xz"

if [ -z "$1" ]; then
	echo "usage: scripts/deps.sh <prefix> [extra cmake args...]"
	exit 1
fi
PREFIX=$1
shift

if [ -f "${PREFIX}/lib/libfreetype.a" ] && [ -f "${PREFIX}/lib/libharfbuzz.a" ]; then
	exit 0
fi

for tool in cmake curl tar; do
	if ! command -v "$tool" >/dev/null 2>&1; then
		echo "deps.sh: $tool is required to build the static freetype / harfbuzz"
		exit 1
	fi
done
GENERATOR="Unix Makefiles"
if command -v ninja >/dev/null 2>&1; then GENERATOR=Ninja; fi

mkdir -p "$PREFIX"
PREFIX=$(cd "$PREFIX" && pwd)
WORK="${PREFIX}/src"
mkdir -p "$WORK"

fetch() { # url file
	if [ ! -f "$2" ]; then
		echo "downloading $1"
		curl -fL --retry 3 -o "$2.part" "$1"
		mv "$2.part" "$2"
	fi
}

fetch "$FREETYPE_URL" "${WORK}/freetype.tar.xz"
fetch "$HARFBUZZ_URL" "${WORK}/harfbuzz.tar.xz"
[ -d "${WORK}/freetype-${FREETYPE_VERSION}" ] || tar -xf "${WORK}/freetype.tar.xz" -C "$WORK"
[ -d "${WORK}/harfbuzz-${HARFBUZZ_VERSION}" ] || tar -xf "${WORK}/harfbuzz.tar.xz" -C "$WORK"

COMMON="-DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DCMAKE_INSTALL_PREFIX=${PREFIX} -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_PREFIX_PATH=${PREFIX} -DCMAKE_POLICY_VERSION_MINIMUM=3.5"

echo "building freetype ${FREETYPE_VERSION} (static, no zlib/png/bzip2/brotli)"
cmake -S "${WORK}/freetype-${FREETYPE_VERSION}" -B "${WORK}/build-freetype" -G "$GENERATOR" $COMMON \
	-DFT_DISABLE_ZLIB=ON -DFT_DISABLE_BZIP2=ON -DFT_DISABLE_PNG=ON -DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_BROTLI=ON "$@" >/dev/null
cmake --build "${WORK}/build-freetype" --target install >/dev/null

# NOTE: freetype is named explicitly, a cross toolchain file re-roots CMAKE_PREFIX_PATH into the sysroot
echo "building harfbuzz ${HARFBUZZ_VERSION} (static, freetype only)"
cmake -S "${WORK}/harfbuzz-${HARFBUZZ_VERSION}" -B "${WORK}/build-harfbuzz" -G "$GENERATOR" $COMMON \
	-DFREETYPE_LIBRARY="${PREFIX}/lib/libfreetype.a" -DFREETYPE_INCLUDE_DIR_ft2build="${PREFIX}/include/freetype2" \
	-DFREETYPE_INCLUDE_DIR_freetype2="${PREFIX}/include/freetype2" \
	-DHB_HAVE_FREETYPE=ON -DHB_HAVE_GLIB=OFF -DHB_HAVE_GOBJECT=OFF -DHB_HAVE_ICU=OFF -DHB_HAVE_GRAPHITE2=OFF \
	-DHB_BUILD_SUBSET=OFF -DHB_BUILD_UTILS=OFF "$@" >/dev/null
cmake --build "${WORK}/build-harfbuzz" --target install >/dev/null

# NOTE: some cmake versions name it libfreetyped.a in debug, we always build release
ls "${PREFIX}/lib/libfreetype.a" "${PREFIX}/lib/libharfbuzz.a" >/dev/null
echo "static deps ready in ${PREFIX}"

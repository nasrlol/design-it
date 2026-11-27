#!/bin/bash
# author: nasr
set -e

date
echo "Compiling design-it"
echo

BUILD_DIR=${BUILD_DIR:-build}
SOURCE_DIR=source
GEN_DIR=${BUILD_DIR}/generated
TARGET="design-it"

DEBUG=${DEBUG:-1}
# NOTE: hot reload: the ui is also built as build/design_ui.so, the running app swaps it in when it
# changes (./reload.sh rebuilds just that). on by default for debug builds, off for release.
HOT_RELOAD=${HOT_RELOAD:-$DEBUG}

INCLUDES="-I${SOURCE_DIR} -I${SOURCE_DIR}/base -I${SOURCE_DIR}/core -I${SOURCE_DIR}/platform -I${SOURCE_DIR}/render -I${SOURCE_DIR}/diagram -I${SOURCE_DIR}/app -I${GEN_DIR}"
INCLUDES+=" $(pkg-config --cflags freetype2 harfbuzz xkbcommon)"

CFLAGS="-std=c++20 -fno-rtti -fno-exceptions -Wall -Wundef -Werror -no-pie -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -Wno-missing-field-initializers -Wno-format-truncation -fno-omit-frame-pointer"
CFLAGS+=" -DWAYLAND=1 -DVULKAN=1"

LIBS="-pthread -lm -ldl -lvulkan -lwayland-client"
LIBS+=" $(pkg-config --libs freetype2 harfbuzz xkbcommon)"

if [ "$DEBUG" -eq 1 ]; then
	CFLAGS+=" -O0 -g3 -DDEBUG=1"
else
	case "$(uname -m)" in
		x86_64|i?86) CFLAGS+=" -O2 -march=native -g -DDEBUG=0" ;;
		*)           CFLAGS+=" -O2 -mcpu=native -g -DDEBUG=0" ;;
	esac
fi

mkdir -p "$BUILD_DIR" "$GEN_DIR"

#- wayland protocols
PROTOCOL_DIR=${SOURCE_DIR}/platform/protocols
for xml in ${PROTOCOL_DIR}/*.xml; do
	name=$(basename "$xml" .xml)
	if [ ! -f "${GEN_DIR}/${name}-client.h" ] || [ "$xml" -nt "${GEN_DIR}/${name}-client.h" ]; then
		wayland-scanner client-header "$xml" "${GEN_DIR}/${name}-client.h"
		wayland-scanner private-code  "$xml" "${GEN_DIR}/${name}-protocol.c"
	fi
done

#- shaders
for shader in ${SOURCE_DIR}/render/shaders/*.{vert,frag}; do
	name=$(basename "$shader" | tr '.' '_')
	glslc -O -mfmt=c "$shader" -o "${GEN_DIR}/${name}.spv.h"
done

echo "Target: [${TARGET}]"
echo "Debug mode $(if [ "${DEBUG:-0}" -eq 1 ]; then echo [TRUE]; else echo [FALSE]; fi)"
echo "Building ${BUILD_DIR}/${TARGET}..."

PROTO_OBJS=""
for c in ${GEN_DIR}/*-protocol.c; do
	obj="${c%.c}.o"
	if [ ! -f "$obj" ] || [ "$c" -nt "$obj" ]; then
		gcc -c -O2 -fPIC "$c" -o "$obj"
	fi
	PROTO_OBJS+=" $obj"
done

if [ "$HOT_RELOAD" -eq 1 ]; then
	CFLAGS+=" -DDESIGN_HOT_RELOAD=1"
	g++ $INCLUDES $CFLAGS -fPIC -shared -DDESIGN_UI_DLL=1 "${SOURCE_DIR}/app/app.cpp" $PROTO_OBJS -fuse-ld=mold -o "${BUILD_DIR}/design_ui.so.tmp" $LIBS &
	SO_PID=$!
fi

# NOTE: the binary defines malloc & co (heap profiling), export them so every library binds to them
EXPORTS=""
for symbol in malloc calloc realloc free memalign aligned_alloc posix_memalign; do EXPORTS+=" -Wl,--export-dynamic-symbol=${symbol}"; done

time g++ $INCLUDES $CFLAGS "${SOURCE_DIR}/app/app.cpp" $PROTO_OBJS -fuse-ld=mold $EXPORTS -o "${BUILD_DIR}/${TARGET}" $LIBS

if [ "$HOT_RELOAD" -eq 1 ]; then
	wait $SO_PID
	mv "${BUILD_DIR}/design_ui.so.tmp" "${BUILD_DIR}/design_ui.so"
fi

echo "==== BUILD SUCCESS ===="

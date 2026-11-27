#!/bin/bash
# author: nasr
# macos build. the counterpart of compile.sh (linux) and build.bat (windows).
#
#   ./build_macos.sh             debug build + hot reload (build/design_ui.dylib), this mac's arch
#   DEBUG=0 ./build_macos.sh     release: one universal (arm64 + x86_64) binary with MoltenVK and
#                                freetype / harfbuzz linked in: build/release/design-it, plus
#                                build/release/design-it.app around the same binary for finder /
#                                dock "open with" and drag and drop onto the dock icon
#
# needs the xcode command line tools (xcode-select --install), cmake + curl for the static deps
# (scripts/deps.sh) and MoltenVK for vulkan:
#   - static (single file): the vulkan sdk from https://vulkan.lunarg.com ships libMoltenVK.a,
#     found through VULKAN_SDK or MOLTENVK_LIB=/path/to/libMoltenVK.a
#   - otherwise the binary loads libMoltenVK.dylib / libvulkan.1.dylib at runtime
#     (brew install molten-vk), fine for development
#
# knobs: DEBUG (1), HOT_RELOAD (= DEBUG), ARCHS (debug: this mac, release: "arm64 x86_64"),
# MACOS_MIN (12.0, what MoltenVK 1.4 is built for), BUILD_DIR, WERROR (1)
set -e
cd "$(dirname "$0")"

date
echo "Compiling design-it (macos)"
echo

DEBUG=${DEBUG:-1}
HOT_RELOAD=${HOT_RELOAD:-$DEBUG}
WERROR=${WERROR:-1}
MACOS_MIN=${MACOS_MIN:-12.0}
if [ "$DEBUG" -eq 1 ]; then
	BUILD_DIR=${BUILD_DIR:-build}
	ARCHS=${ARCHS:-$(uname -m)}
else
	BUILD_DIR=${BUILD_DIR:-build/release}
	ARCHS=${ARCHS:-"arm64 x86_64"}
fi
SOURCE_DIR=source
GEN_DIR=${BUILD_DIR}/generated
TARGET=design-it
mkdir -p "$BUILD_DIR" "$GEN_DIR"

ARCH_FLAGS=""
CMAKE_ARCHS=""
for arch in $ARCHS; do
	ARCH_FLAGS+=" -arch $arch"
	CMAKE_ARCHS+="${CMAKE_ARCHS:+;}$arch"
done

INCLUDES="-I${SOURCE_DIR} -I${SOURCE_DIR}/base -I${SOURCE_DIR}/core -I${SOURCE_DIR}/platform -I${SOURCE_DIR}/render -I${SOURCE_DIR}/diagram -I${SOURCE_DIR}/app -I${GEN_DIR} -I${SOURCE_DIR}/render/shaders/prebuilt -I${SOURCE_DIR}/third_party"
WARN="-Wall -Wundef -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -Wno-missing-field-initializers -Wno-unknown-warning-option"
if [ "$WERROR" -eq 1 ]; then WARN+=" -Werror"; fi
COMMON="$ARCH_FLAGS -mmacosx-version-min=${MACOS_MIN} -fno-omit-frame-pointer -DVULKAN=1"
if [ "$DEBUG" -eq 1 ]; then COMMON+=" -O0 -g -DDEBUG=1"; else COMMON+=" -O2 -g -DDEBUG=0"; fi
CXXFLAGS="-std=c++20 -fno-rtti -fno-exceptions $WARN $COMMON"
OBJCFLAGS="-std=c++20 -fobjc-arc -fno-exceptions $WARN $COMMON"

#- static freetype + harfbuzz (universal when ARCHS has both)
DEPS_DIR=${DEPS_DIR:-build/deps/macos-$(echo "$ARCHS" | tr ' ' '-')}
scripts/deps.sh "$DEPS_DIR" "-DCMAKE_OSX_ARCHITECTURES=${CMAKE_ARCHS}" "-DCMAKE_OSX_DEPLOYMENT_TARGET=${MACOS_MIN}"
INCLUDES+=" -I${DEPS_DIR}/include/freetype2 -I${DEPS_DIR}/include/harfbuzz"
LIBS="${DEPS_DIR}/lib/libharfbuzz.a ${DEPS_DIR}/lib/libfreetype.a"
FRAMEWORKS="-framework Cocoa -framework QuartzCore -framework Metal -framework IOSurface -framework IOKit -framework CoreGraphics -framework Foundation"

#- MoltenVK
if [ -z "$MOLTENVK_LIB" ] && [ -n "$VULKAN_SDK" ]; then
	for candidate in \
		"$VULKAN_SDK/lib/MoltenVK.xcframework/macos-arm64_x86_64/libMoltenVK.a" \
		"$VULKAN_SDK/../MoltenVK/MoltenVK.xcframework/macos-arm64_x86_64/libMoltenVK.a" \
		"$VULKAN_SDK/../macOS/lib/MoltenVK.xcframework/macos-arm64_x86_64/libMoltenVK.a" \
		"$VULKAN_SDK/MoltenVK/MoltenVK.xcframework/macos-arm64_x86_64/libMoltenVK.a"; do
		if [ -f "$candidate" ]; then MOLTENVK_LIB=$candidate; break; fi
	done
fi
if [ -n "$MOLTENVK_LIB" ] && [ -f "$MOLTENVK_LIB" ]; then
	echo "MoltenVK: static ($MOLTENVK_LIB)"
	CXXFLAGS+=" -DVK_STATIC_MOLTENVK=1"
	LIBS+=" $MOLTENVK_LIB" # NOTE: its c++ runtime comes from clang++ linking libc++ anyway
else
	echo "MoltenVK: loaded at runtime (no libMoltenVK.a found: set VULKAN_SDK or MOLTENVK_LIB for a single file build)"
fi

#- shaders (optional, prebuilt ones are checked in)
if command -v glslc >/dev/null 2>&1; then
	for shader in ${SOURCE_DIR}/render/shaders/*.{vert,frag}; do
		name=$(basename "$shader" | tr '.' '_')
		glslc -O -mfmt=c "$shader" -o "${GEN_DIR}/${name}.spv.h"
	done
fi

echo "Target: [${TARGET}] ${ARCHS}, macos ${MACOS_MIN}+"
echo "Building ${BUILD_DIR}/${TARGET}..."

#- the cocoa layer: its own objective-c++ translation unit
clang++ $INCLUDES $OBJCFLAGS -x objective-c++ -c "${SOURCE_DIR}/platform/platform_macos.mm" -o "${BUILD_DIR}/platform_macos.o"

HOST_FLAGS=""
if [ "$HOT_RELOAD" -eq 1 ]; then
	HOST_FLAGS="-DDESIGN_HOT_RELOAD=1"
	# NOTE: the ui dylib calls the macos_* platform functions, they resolve against the host
	clang++ $INCLUDES $CXXFLAGS -DDESIGN_HOT_RELOAD=1 -DDESIGN_UI_DLL=1 -dynamiclib -undefined dynamic_lookup \
		"${SOURCE_DIR}/app/app.cpp" -o "${BUILD_DIR}/design_ui.dylib.tmp" $LIBS $FRAMEWORKS &
	DYLIB_PID=$!
fi

clang++ $INCLUDES $CXXFLAGS $HOST_FLAGS "${SOURCE_DIR}/app/app.cpp" "${BUILD_DIR}/platform_macos.o" -o "${BUILD_DIR}/${TARGET}" $LIBS $FRAMEWORKS

if [ "$HOT_RELOAD" -eq 1 ]; then
	wait $DYLIB_PID
	mv "${BUILD_DIR}/design_ui.dylib.tmp" "${BUILD_DIR}/design_ui.dylib"
fi

#- release: an .app around the same binary (finder "open with", drop files on the dock icon)
if [ "$DEBUG" -eq 0 ]; then
	APP="${BUILD_DIR}/${TARGET}.app"
	rm -rf "$APP"
	mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
	cp "${BUILD_DIR}/${TARGET}" "$APP/Contents/MacOS/${TARGET}"
	cp data/macos/Info.plist "$APP/Contents/Info.plist"
	# NOTE: ad hoc signature, arm64 refuses to run unsigned code. real distribution wants a
	# developer id signature + notarization instead (codesign --sign "Developer ID ...")
	codesign --force --sign - "${BUILD_DIR}/${TARGET}" >/dev/null 2>&1 || true
	codesign --force --sign - "$APP" >/dev/null 2>&1 || true
	echo "single file: ${BUILD_DIR}/${TARGET} ($(lipo -archs "${BUILD_DIR}/${TARGET}" 2>/dev/null))"
	echo "app bundle:  ${APP}"
	echo "dynamic libraries it needs (system only):"
	otool -arch "$(echo $ARCHS | cut -d" " -f1)" -L "${BUILD_DIR}/${TARGET}" | tail -n +2 | awk '{print "  " $1}'
fi

echo "==== BUILD SUCCESS ===="

#!/bin/bash
# author: nasr
# iPadOS / iOS build script. counterpart of build_macos.sh, compile.sh (linux) and build.bat (windows).
#
#   ./build_ios.sh                  device build (iphoneos arm64) -> build/ios/design-it.app
#   SIMULATOR=1 ./build_ios.sh      iPad Simulator build (iphonesimulator) -> build/ios-sim/design-it.app
#   DEBUG=0 ./build_ios.sh          optimized release build (-O2)
#
# requires Xcode (with iOS SDK installed), cmake + curl for static freetype / harfbuzz (scripts/deps.sh),
# and MoltenVK.xcframework (from the LunarG Vulkan SDK or MOLTENVK_LIB=/path/to/libMoltenVK.a).
#
# to run in the iPad Simulator after building with SIMULATOR=1:
#   xcrun simctl install booted build/ios-sim/design-it.app
#   xcrun simctl launch booted dev.design-it.ios
set -e
cd "$(dirname "$0")"

date
echo "Compiling design-it (iPadOS / iOS)"
echo

DEBUG=${DEBUG:-1}
SIMULATOR=${SIMULATOR:-0}
WERROR=${WERROR:-1}
IOS_MIN=${IOS_MIN:-15.0}

if [ "$SIMULATOR" -eq 1 ]; then
	SDK=iphonesimulator
	ARCHS=${ARCHS:-$(uname -m)}
	BUILD_DIR=${BUILD_DIR:-build/ios-sim}
	MIN_FLAG="-mios-simulator-version-min=${IOS_MIN}"
	MVK_SLICE="ios-arm64_x86_64-simulator"
else
	SDK=iphoneos
	ARCHS=${ARCHS:-arm64}
	BUILD_DIR=${BUILD_DIR:-build/ios}
	MIN_FLAG="-miphoneos-version-min=${IOS_MIN}"
	MVK_SLICE="ios-arm64"
fi

SYSROOT=$(xcrun --sdk "$SDK" --show-sdk-path)
CXX=$(xcrun --sdk "$SDK" --find clang++)
CC=$(xcrun --sdk "$SDK" --find clang)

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
COMMON="-isysroot ${SYSROOT} $ARCH_FLAGS $MIN_FLAG -fno-omit-frame-pointer -DVULKAN=1 -DPLATFORM_IOS=1"
if [ "$DEBUG" -eq 1 ]; then COMMON+=" -O0 -g -DDEBUG=1"; else COMMON+=" -O2 -g -DDEBUG=0"; fi
CXXFLAGS="-std=c++20 -fno-rtti -fno-exceptions $WARN $COMMON"
OBJCFLAGS="-std=c++20 -fobjc-arc -fno-exceptions $WARN $COMMON"

#- static freetype + harfbuzz cross-compiled for iOS / iOS Simulator
DEPS_DIR=${DEPS_DIR:-build/deps/${SDK}-$(echo "$ARCHS" | tr ' ' '-')}
CC="$CC" CXX="$CXX" scripts/deps.sh "$DEPS_DIR" \
	"-DCMAKE_SYSTEM_NAME=iOS" \
	"-DCMAKE_OSX_SYSROOT=${SYSROOT}" \
	"-DCMAKE_OSX_ARCHITECTURES=${CMAKE_ARCHS}" \
	"-DCMAKE_OSX_DEPLOYMENT_TARGET=${IOS_MIN}"

INCLUDES+=" -I${DEPS_DIR}/include/freetype2 -I${DEPS_DIR}/include/harfbuzz"
LIBS="${DEPS_DIR}/lib/libharfbuzz.a ${DEPS_DIR}/lib/libfreetype.a"
FRAMEWORKS="-framework UIKit -framework QuartzCore -framework Metal -framework IOSurface -framework CoreGraphics -framework Foundation -framework UniformTypeIdentifiers"

#- MoltenVK (statically linked on iOS)
if [ -z "$MOLTENVK_LIB" ] && [ -n "$VULKAN_SDK" ]; then
	for candidate in \
		"$VULKAN_SDK/lib/MoltenVK.xcframework/${MVK_SLICE}/libMoltenVK.a" \
		"$VULKAN_SDK/../MoltenVK/MoltenVK.xcframework/${MVK_SLICE}/libMoltenVK.a" \
		"$VULKAN_SDK/MoltenVK/MoltenVK.xcframework/${MVK_SLICE}/libMoltenVK.a"; do
		if [ -f "$candidate" ]; then MOLTENVK_LIB=$candidate; break; fi
	done
fi
if [ -n "$MOLTENVK_LIB" ] && [ -f "$MOLTENVK_LIB" ]; then
	echo "MoltenVK: static ($MOLTENVK_LIB)"
	CXXFLAGS+=" -DVK_STATIC_MOLTENVK=1"
	LIBS+=" $MOLTENVK_LIB"
else
	echo "warning: libMoltenVK.a (${MVK_SLICE}) not found. Set VULKAN_SDK or MOLTENVK_LIB=/path/to/libMoltenVK.a"
fi

#- shaders (optional, prebuilt ones are checked in)
if command -v glslc >/dev/null 2>&1; then
	for shader in ${SOURCE_DIR}/render/shaders/*.{vert,frag}; do
		name=$(basename "$shader" | tr '.' '_')
		glslc -O -mfmt=c "$shader" -o "${GEN_DIR}/${name}.spv.h"
	done
fi

echo "Target: [${TARGET}] ${SDK} (${ARCHS}), iOS ${IOS_MIN}+"
echo "Building ${BUILD_DIR}/${TARGET}.app..."

#- the UIKit layer: its own Objective-C++ translation unit
"$CXX" $INCLUDES $OBJCFLAGS -x objective-c++ -c "${SOURCE_DIR}/platform/platform_ios.mm" -o "${BUILD_DIR}/platform_ios.o"

#- unity build + link into .app bundle
APP="${BUILD_DIR}/${TARGET}.app"
rm -rf "$APP"
mkdir -p "$APP"

"$CXX" $INCLUDES $CXXFLAGS "${SOURCE_DIR}/app/app.cpp" "${BUILD_DIR}/platform_ios.o" -o "${APP}/${TARGET}" $LIBS $FRAMEWORKS
cp data/ios/Info.plist "$APP/Info.plist"

if [ "$SIMULATOR" -eq 1 ]; then
	codesign --force --sign - "$APP" >/dev/null 2>&1 || true
elif [ -n "$CODESIGN_IDENTITY" ]; then
	codesign --force --sign "$CODESIGN_IDENTITY" --entitlements "${CODESIGN_ENTITLEMENTS:-/dev/null}" "$APP"
else
	codesign --force --sign - "$APP" >/dev/null 2>&1 || true
fi

echo
echo "Built iPadOS bundle: ${APP}"

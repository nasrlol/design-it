#!/bin/bash
# author: nasr
# release builds for every system that can be built from linux, cross compiled with zig:
#
#   scripts/release.sh            build build/dist/: linux x86_64 + aarch64 (glibc 2.35+),
#                                 windows x64 + arm64, and SHA256SUMS
#   scripts/release.sh linux      only some of them: linux-x86_64 linux-aarch64 windows-x64
#                                 windows-arm64, or the shorthands linux / windows
#
# macos can't be built from linux (it needs apple's sdk frameworks and MoltenVK): build_macos.sh
# on a mac.
#
# the linux builds link against glibc 2.35 (zig's glibc stubs) instead of this machine's, so they
# run on any distro from ubuntu 22.04 on. freetype + harfbuzz are linked in statically
# (scripts/deps.sh, built once per target into build/deps/), libwayland-client, libX11 and
# libxkbcommon come from the user's system at runtime.
#
# needs: zig, cmake, ninja, curl, pkg-config, wayland-scanner, llvm-strip, the wayland / x11 /
# xkbcommon headers, and for linux aarch64 the aarch64 builds of those three libraries to link
# against. with nix (NixOS) the script enters a shell with all of it by itself, and fetches the
# aarch64 libraries from the binary cache. without nix, install the tools and point
# AARCH64_LIB_DIRS at directories with aarch64 libwayland-client.so, libX11.so, libxkbcommon.so.
#
# publishing is left to you, once the files look right:
#   git tag -a v0.4.0 -m "design-it 0.4.0" && git push origin main v0.4.0
#   gh release create v0.4.0 --title "design-it 0.4.0" --notes-file notes.md build/dist/*
set -e
cd "$(dirname "$0")/.."
ROOT=$(pwd)

#- the build environment (nix)
need_tools() {
	for tool in zig cmake ninja curl pkg-config wayland-scanner llvm-strip; do
		command -v "$tool" >/dev/null 2>&1 || return 0
	done
	pkg-config --exists wayland-client x11 xkbcommon || return 0
	return 1
}
if [ -z "$DESIGN_IT_RELEASE_SHELL" ] && need_tools; then
	if ! command -v nix >/dev/null 2>&1; then
		echo "release.sh: missing tools (zig cmake ninja curl pkg-config wayland-scanner llvm-strip,"
		echo "wayland / x11 / xkbcommon headers) and no nix to fetch them"
		exit 1
	fi
	echo "entering a nix shell with the release tools..."
	export DESIGN_IT_RELEASE_SHELL=1
	exec nix develop --impure --expr '
		with (builtins.getFlake "nixpkgs").legacyPackages.${builtins.currentSystem};
		mkShell {
			packages    = [ zig cmake ninja curl pkg-config wayland-scanner llvm ];
			buildInputs = [ wayland libx11 libxkbcommon ];
		}' --command bash "$0" "$@"
fi

#- what to build
TARGETS="$*"
[ -z "$TARGETS" ] && TARGETS="linux windows"
TARGETS=$(echo " $TARGETS " | sed 's/ linux / linux-x86_64 linux-aarch64 /; s/ windows / windows-x64 windows-arm64 /')

TOOLS=$ROOT/build/release-tools
DIST=$ROOT/build/dist
mkdir -p "$TOOLS" "$DIST"
ZIG=$(command -v zig)

# NOTE: cmake wants a compiler as one executable, so every zig target gets a tiny wrapper
wrap() { # name, command...
	local name=$1; shift
	printf '#!/bin/sh\nexec %s "$@"\n' "$*" > "$TOOLS/$name"
	chmod +x "$TOOLS/$name"
}
wrap zar     "$ZIG" ar
wrap zranlib "$ZIG" ranlib
wrap zrc     "$ZIG" rc

# static freetype + harfbuzz for a zig target, once
deps() { # zig target, deps dir, cmake system name, cmake processor
	local name=$(echo "$1" | tr '.' '_')
	wrap "cc-$name"  "$ZIG" cc  -target "$1"
	wrap "cxx-$name" "$ZIG" c++ -target "$1"
	CC="$TOOLS/cc-$name" CXX="$TOOLS/cxx-$name" sh scripts/deps.sh "$2" \
		-DCMAKE_SYSTEM_NAME="$3" -DCMAKE_SYSTEM_PROCESSOR="$4" \
		-DCMAKE_AR="$TOOLS/zar" -DCMAKE_RANLIB="$TOOLS/zranlib" -DCMAKE_RC_COMPILER="$TOOLS/zrc"
}

# headers of the system libraries, from this machine (they're the same on every architecture)
SYS_CFLAGS=$(pkg-config --cflags wayland-client x11 xkbcommon)

#- linux (compile.sh with zig as the compiler)
# NOTE: --allow-shlib-undefined: the libraries we link against here may be newer than glibc 2.35,
# but only their sonames end up in the binary, the user's own copies are loaded at runtime
linux() { # arch (x86_64 | aarch64), -L flags for its system libraries
	local arch=$1 libs=$2
	local target="$arch-linux-gnu.2.35"
	local out="build/release-linux-$arch"
	local deps_dir="build/deps/linux-$arch-glibc235"
	echo
	echo "==== linux $arch ===="
	deps "$target" "$deps_dir" Linux "$arch"
	# compile.sh builds the wayland protocol glue with `gcc`: for another architecture that has
	# to be zig too
	local path="$PATH"
	if [ "$arch" != "$(uname -m)" ]; then
		mkdir -p "$TOOLS/gcc-$arch"
		printf '#!/bin/sh\nexec %s cc -target %s %s "$@"\n' "$ZIG" "$target" "$SYS_CFLAGS" > "$TOOLS/gcc-$arch/gcc"
		chmod +x "$TOOLS/gcc-$arch/gcc"
		path="$TOOLS/gcc-$arch:$PATH"
	fi
	PATH="$path" \
	CXX="$ZIG c++ -target $target -Wno-unused-command-line-argument -Wl,--allow-shlib-undefined $libs $SYS_CFLAGS" \
	DEPS_DIR="$deps_dir" BUILD_DIR="$out" DEBUG=0 HOT_RELOAD=0 STATIC=1 bash ./compile.sh
	llvm-strip -o "$DIST/design-it-linux-$arch" "$out/design-it"
	chmod +x "$DIST/design-it-linux-$arch"
}

aarch64_libs() {
	if [ -n "$AARCH64_LIB_DIRS" ]; then
		for dir in $AARCH64_LIB_DIRS; do printf -- '-L%s ' "$dir"; done
		return
	fi
	if ! command -v nix >/dev/null 2>&1; then
		echo "release.sh: linux aarch64 needs AARCH64_LIB_DIRS (aarch64 libwayland-client, libX11, libxkbcommon)" >&2
		exit 1
	fi
	for pkg in wayland libx11 libxkbcommon; do
		printf -- '-L%s/lib ' "$(nix build --no-link --print-out-paths "nixpkgs#legacyPackages.aarch64-linux.$pkg.out")"
	done
}

#- windows (the flags of build.bat's mingw release, with zig as the compiler)
windows() { # x64 | arm64
	local arch=$1 zarch
	case $arch in x64) zarch=x86_64;; arm64) zarch=aarch64;; esac
	local target="$zarch-windows-gnu"
	local out="build/release-windows-$arch"
	local deps_dir="build/deps/windows-zig-$arch"
	echo
	echo "==== windows $arch ===="
	deps "$target" "$deps_dir" Windows "$zarch"
	mkdir -p "$out/generated" "$out/lib"
	# NOTE: zig's mingw has no import library for WaitOnAddress / WakeByAddress*, make one
	printf 'LIBRARY api-ms-win-core-synch-l1-2-0.dll\nEXPORTS\nWaitOnAddress\nWakeByAddressSingle\nWakeByAddressAll\n' > "$out/lib/synchronization.def"
	local machine=i386:x86-64; [ "$arch" = arm64 ] && machine=arm64
	"$ZIG" dlltool -d "$out/lib/synchronization.def" -l "$out/lib/libsynchronization.a" -m "$machine"

	local src=source
	local includes="-I$src -I$src/base -I$src/core -I$src/platform -I$src/render -I$src/diagram -I$src/app -I$out/generated -I$src/render/shaders/prebuilt -I$src/third_party -I$deps_dir/include/freetype2 -I$deps_dir/include/harfbuzz -I$deps_dir/include"
	local cflags="-std=c++20 -fno-rtti -fno-exceptions -Wall -Wundef -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -Wno-missing-field-initializers -fno-omit-frame-pointer -DVULKAN=1 -Werror -O2 -DDEBUG=0"
	local libs="-L$out/lib $deps_dir/lib/libharfbuzz.a $deps_dir/lib/libfreetype.a -luser32 -lshell32 -lwinmm -lsynchronization -lpsapi"
	"$ZIG" rc /fo "$out/design-it.res" data/windows/design-it.rc
	echo "Building $out/design-it.exe..."
	"$ZIG" c++ -target "$target" $includes $cflags $src/app/app.cpp "$out/design-it.res" -o "$out/design-it.exe" -Wl,--subsystem,windows $libs
	cp "$out/design-it.exe" "$DIST/design-it-windows-$arch.exe"
}

for target in $TARGETS; do
	case $target in
		linux-x86_64)  linux x86_64 "$(pkg-config --libs-only-L wayland-client x11 xkbcommon)" ;;
		linux-aarch64) linux aarch64 "$(aarch64_libs)" ;;
		windows-x64)   windows x64 ;;
		windows-arm64) windows arm64 ;;
		*) echo "release.sh: unknown target $target"; exit 1 ;;
	esac
done

cd "$DIST"
rm -f SHA256SUMS
sha256sum design-it-* > SHA256SUMS
echo
echo "==== release files in build/dist ===="
ls -l

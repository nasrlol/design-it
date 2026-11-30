#!/bin/bash
# author: nasr
#
# builds a release binary and installs it with a desktop entry and an icon.
#
#   ./install.sh                    install into ~/.local (no root needed)
#   PREFIX=/usr/local sudo ./install.sh
#   DESTDIR=pkg PREFIX=/usr ./install.sh   staged install for packaging
#   ./install.sh --uninstall        remove it again (keeps saved settings)
set -e

cd "$(dirname "$0")"

PREFIX=${PREFIX:-$HOME/.local}
DESTDIR=${DESTDIR:-}
NAME=design-it

BIN_DIR="${DESTDIR}${PREFIX}/bin"
LIB_DIR="${DESTDIR}${PREFIX}/lib/${NAME}"
APP_DIR="${DESTDIR}${PREFIX}/share/applications"
ICON_ROOT="${DESTDIR}${PREFIX}/share/icons/hicolor"
ICON_DIR="${ICON_ROOT}/scalable/apps"
DOC_DIR="${DESTDIR}${PREFIX}/share/doc/${NAME}"

refresh_caches() {
	[ -n "$DESTDIR" ] && return 0
	command -v update-desktop-database >/dev/null && update-desktop-database -q "$APP_DIR" || true
	command -v gtk-update-icon-cache   >/dev/null && gtk-update-icon-cache -q -t "$ICON_ROOT" 2>/dev/null || true
}

if [ "$1" = "--uninstall" ]; then
	rm -f "${BIN_DIR}/${NAME}" "${APP_DIR}/${NAME}.desktop" "${ICON_DIR}/${NAME}.svg"
	rm -rf "${LIB_DIR}" "${DOC_DIR}"
	refresh_caches
	echo "uninstalled ${NAME} from ${PREFIX}"
	echo "settings and layout are kept in \${XDG_DATA_HOME:-~/.local/share}/${NAME}"
	exit 0
fi

if [ -n "$1" ]; then
	sed -n '4,9p' "$0" | sed 's/^# \{0,1\}//'
	exit 1
fi

#- build
# NOTE: separate build dir, so installing never clobbers the debug build in build/.
# HOT_RELOAD=1 by default so running system-wide instances pick up UI updates live!
HOT_RELOAD=${HOT_RELOAD:-1}
if [ ! -f "build/release/${NAME}" ] || [ "${SKIP_BUILD:-0}" != "1" ]; then
	BUILD_DIR=build/release DEBUG=0 HOT_RELOAD="${HOT_RELOAD}" ./compile.sh
fi

#- install (atomic rename for .so so running instances hot-reload cleanly)
install -Dm755 "build/release/${NAME}"  "${BIN_DIR}/${NAME}"
if [ -f "build/release/design_ui.so" ]; then
	install -d "${LIB_DIR}"
	install -m755 "build/release/design_ui.so" "${LIB_DIR}/design_ui.so.tmp"
	mv -f "${LIB_DIR}/design_ui.so.tmp" "${LIB_DIR}/design_ui.so"
fi
if [ -f "data/${NAME}.svg" ]; then
	install -Dm644 "data/${NAME}.svg"   "${ICON_DIR}/${NAME}.svg"
else
	echo "note: data/${NAME}.svg is missing, skipping the icon"
fi
install -d "$APP_DIR"
sed "s|^Exec=${NAME}|Exec=${PREFIX}/bin/${NAME}|" "data/${NAME}.desktop" > "${APP_DIR}/${NAME}.desktop"
chmod 644 "${APP_DIR}/${NAME}.desktop"

if [ -d "docs" ]; then
	install -Dm644 help.txt             "${DOC_DIR}/help.txt"
	install -Dm644 docs/DESIGNING.md    "${DOC_DIR}/DESIGNING.md"
	install -Dm644 docs/IMPORT_AND_DSL.md "${DOC_DIR}/IMPORT_AND_DSL.md"
fi

refresh_caches

echo
echo "installed:"
echo "  ${BIN_DIR}/${NAME}"
[ -f "${LIB_DIR}/design_ui.so" ] && echo "  ${LIB_DIR}/design_ui.so (live hot-reloadable)"
echo "  ${APP_DIR}/${NAME}.desktop"
[ -f "${ICON_DIR}/${NAME}.svg" ] && echo "  ${ICON_DIR}/${NAME}.svg"
echo "  ${DOC_DIR}/"

case ":$PATH:" in
	*":${PREFIX}/bin:"*) ;;
	*) echo "note: ${PREFIX}/bin is not on your PATH" ;;
esac

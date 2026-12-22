#!/bin/sh
# macos-zig.sh: the macOS release, one universal hako (arm64, x86_64) with studio in it,
# built by zig on any system, as the engine's is. GitHub had no Mac to build v0.4.9 on
# (cancelled unstarted), so the release builds it on Linux. The oldest macOS is chosen on
# purpose: 11 on Apple silicon (its first), 10.15 on Intel; Apple's toolchain stamped the
# build machine's own. zig's linker signs the arm64 slice ad hoc, which Apple silicon
# requires; tools/macfat.py joins the slices as lipo would.
#   sh tools/macos-zig.sh [OUT]   build it (default ./hako)
#   sh tools/macos-zig.sh check   build it here and check it: two slices lipo reads, the
#                                 arm64 one signed, the Intel one runs and answers with
#                                 its page, neither asking for a newer macOS than chosen
#                                 (skipped without zig or off macOS)
# ZIG=path names zig.
set -eu
cd "$(dirname "$0")/.."
ZIG=${ZIG:-zig}
FLAGS="-O2 -Wall -Wextra -DHAKO_EMBED_WEB -Wno-date-time"
B=$(mktemp -d "${TMPDIR:-/tmp}/hako-mac.XXXXXX")
trap 'rm -rf "$B"' EXIT

build() {
	# shellcheck disable=SC2086
	"$ZIG" cc -target aarch64-macos.11.0 -mcpu=apple_m1 $FLAGS -o "$B/arm64" hako.c -lpthread
	# shellcheck disable=SC2086
	"$ZIG" cc -target x86_64-macos.10.15 -mcpu=x86_64 $FLAGS -o "$B/x86_64" hako.c -lpthread
	python3 tools/macfat.py "$1" arm64="$B/arm64" x86_64="$B/x86_64"
}

case "${1:-hako}" in
check)
	if ! command -v "$ZIG" >/dev/null 2>&1 || [ "$(uname -s)" != Darwin ]; then echo "macos-check: needs zig on a Mac, skipped"; exit 0; fi
	out=$B/hako
	build "$out" 2>"$B/cc.log" || { cat "$B/cc.log"; exit 1; }
	[ ! -s "$B/cc.log" ] || { cat "$B/cc.log"; echo "macos-check: warnings"; exit 1; }
	[ "$(lipo -archs "$out")" = "x86_64 arm64" ] || [ "$(lipo -archs "$out")" = "arm64 x86_64" ] || { echo "macos-check: slices are '$(lipo -archs "$out")'"; exit 1; }
	codesign -v --arch arm64 "$out" || { echo "macos-check: the arm64 slice is not signed"; exit 1; }
	lipo "$out" -thin x86_64 -output "$B/run"
	"$B/run" --version | grep -q "^hako v" || { echo "macos-check: the x86_64 slice does not run here"; exit 1; }
	HAKO_BIN="$B/run" HAKO_TEST_PORT=18789 HAKO_TEST_GPORT=18915 sh tools/serve-test.sh >"$B/serve.log" 2>&1 || { grep FAIL "$B/serve.log"; echo "macos-check: test-serve fails on it"; exit 1; }
	for a in arm64:11.0 x86_64:10.15; do
		m=$(otool -arch "${a%%:*}" -l "$out" | awk '/minos/ {print $2; exit}')
		[ "$m" = "${a#*:}" ] || { echo "macos-check: ${a%%:*} asks for macOS $m"; exit 1; }
	done
	echo "macos-check: universal hako by zig: arm64 (signed, macOS 11) and x86_64 (run here, macOS 10.15)" ;;
*) build "$1" ;;
esac

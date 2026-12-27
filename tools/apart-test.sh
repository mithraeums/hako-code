#!/bin/sh
# apart-test.sh: this repo builds and passes apart from its neighbors. What it
# takes from them is named and taken on purpose, and a change next door is not a
# change, or a failure, here (12-09: every studio edit changed this repo and
# failed its gate until the page was copied in; a theme edit in the editor did
# the same). Usage: sh tools/apart-test.sh
cd "$(dirname "$0")/.." || exit 1
fail=0
say() { echo "FAIL  $*"; fail=1; }
tmp=$(mktemp -d "${TMPDIR:-/tmp}/apart-test.XXXXXX") || exit 1
trap 'rm -rf "$tmp"' EXIT

# the page hako --serve carries is one named hako-studio release
tag=$(sed -n 's/^#define HAKO_WEB_STUDIO "\(.*\)"$/\1/p' hako_web.h)
echo "$tag" | grep -qE '^v[0-9]+\.[0-9]+\.[0-9]+$' || say "hako_web.h names no hako-studio release: '$tag'"

# and that release's page, byte for byte, when a studio checkout has the tag
have=$(sed -n 's/^#define HAKO_WEB_SRC_HASH "\(.*\)"$/\1/p' hako_web.h)
if [ -n "$tag" ] && git -C ../hako-studio cat-file -e "$tag:index.html" 2>/dev/null; then
	want=$(git -C ../hako-studio show "$tag:index.html" | shasum -a 256 | cut -c1-16)
	[ "$want" = "$have" ] || say "hako_web.h is not hako-studio $tag's page ($have, the tag's is $want)"
fi

# a newer page next door does not get built in
sleep 1; echo '<!doctype html><title>newer</title>' > "$tmp/index.html"
if make -n WEB=1 STUDIO_UI="$tmp/index.html" hako_web.h 2>/dev/null | grep -q embed; then
	say "a build takes the page from a studio checkout"
fi

# a theme the editor has and this repo does not is a note, not a failure
if [ -f ../hako-edit/tools/themes.py ] && [ -f ../hako-edit/hake.c ]; then
	mkdir -p "$tmp/hako-edit/tools" "$tmp/hako-code"
	cp ../hako-edit/tools/themes.py "$tmp/hako-edit/tools/"
	awk '{ print } /HK_THEMES\[\] = \{/ { getline; print; sub(/\{"[a-z0-9-]+",/, "{\"apart\","); print }' ../hako-edit/hake.c > "$tmp/hako-edit/hake.c"
	cp hako.c "$tmp/hako-code/hako.c"
	if make -s themes-check THEMES_PY="$tmp/hako-edit/tools/themes.py" >"$tmp/log" 2>&1; then
		grep -q differs "$tmp/log" || say "the theme check did not see the editor's new theme: $(cat "$tmp/log")"
	else say "the theme check failed on a theme the editor has and this repo does not"; sed 's/^/      /' "$tmp/log"; fi
	cmp -s hako.c "$tmp/hako-code/hako.c" || say "the theme check wrote hako.c"
fi

# a release does not hang on GitHub having a Mac free. One that had none for 15
# minutes ended as failed with all of it published (v0.4.9), and the cross sits on
# the commit, so a file of its own is not enough: it may not run on a tag or main
for f in .github/workflows/*.yml; do
	grep -qsE '(runs-on|os): *macos' "$f" || continue
	on=$(awk '/^on:/ { on = 1; next } /^[^ #]/ { on = 0 } on && NF' "$f" | tr -d ' \n')
	[ "$on" = 'push:branches:["release-v*"]' ] || say "$f waits for a Mac on more than a release's branch: $on"
done

[ $fail = 0 ] || exit 1
echo "apart: hako --serve carries hako-studio $tag; neighbors' changes wait to be taken"

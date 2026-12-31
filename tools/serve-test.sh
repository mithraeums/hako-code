#!/bin/sh
# The --serve answer contract, driven with curl. No model, no network.
# A request the browser never answers must not wedge the serve loop, and an
# answer posted while nothing waits must not resolve the next request.
BIN=${HAKO_BIN:-./hako}
export HAKO_UPDATE_CHECK=0          # never ask GitHub from a test
T=$(mktemp -d "${TMPDIR:-/tmp}/hako-serve.XXXXXX") || exit 1
P=${HAKO_TEST_PORT:-18787}
U=http://127.0.0.1:$P
fail=0
ok() { echo "  ok   $1"; }
no() { echo "  FAIL $1"; fail=1; }

start() {
	rm -rf "$T/h" "$T/p"; mkdir -p "$T/h" "$T/p"
	[ -f "$T/rc" ] && cp "$T/rc" "$T/h/.hakorc"
	HOME="$T/h" "$BIN" --serve --port $P --dir "$T/p" </dev/null >"$T/serve.out" 2>&1 &
	pid=$!
	i=0; until curl -s -o /dev/null "$U/api/state" || [ $i -ge 50 ]; do sleep 0.1; i=$((i+1)); done
	: >"$T/ev"
	curl -s -N "$U/api/events" >"$T/ev" 2>/dev/null &
	cp=$!
	evup
}
# the page's stream is up once it has hako's init (the file emptied first: the last
# section's events said it was up at once): a turn sent before that lost its first
# words, which only go to a stream already there (a gate under load, 12-21)
evup() { i=0; until [ -s "$T/ev" ] || [ $i -ge 50 ]; do sleep 0.1; i=$((i+1)); done; }
finish() { kill $cp $pid 2>/dev/null; wait $cp $pid 2>/dev/null; }
slash() { curl -s -o /dev/null -X POST --data "$1" "$U/api/slash"; }
dones() { grep -c '"type":"done"' "$T/ev"; }

# Asked for its version or its help, or given a flag it does not have, hako leaves nothing behind.
# Each of these saved the settings of the folder it was asked in as those every new folder starts
# with, so a look at the version could change your model (12-26)
mkdir -p "$T/h0/.hako"; printf 'ai_provider=mithraeum\nai_model=mine\n' >"$T/h0/.hako/state"; cp "$T/h0/.hako/state" "$T/st0"
for a in --version --help --no-such-flag; do HOME="$T/h0" "$BIN" $a </dev/null >/dev/null 2>&1; done
n=$(find "$T/h0" | wc -l | tr -d ' ')
cmp -s "$T/st0" "$T/h0/.hako/state" && [ "$n" = 3 ] && ok "--version, --help and a wrong flag leave nothing behind" || no "--version or --help wrote to ~/.hako ($n entries there, 3 before)"

# 12-26: --update worked in /tmp, in a folder named after the clock. On a Linux whose /tmp is a disk
# of its own the last step always failed, and somebody else could have had that folder first. A
# curl of ours plays GitHub: a release, its checksum (as told), and a note of where each was put
mkdir -p "$T/up/bin" "$T/up/as"
cat >"$T/up/as/curl" <<'CURL'
#!/bin/sh
case $* in *api.github.com*) echo '{ "tag_name": "v9.9.9" }'; exit;; esac
for a; do [ "$was" = -o ] && to=$a; was=$a; done
ls -ld "$(dirname "$to")" >>"$UP/log"
case $to in
*.sha256) echo "$SUM  hako" >"$to";;
*) n=$(basename "$to" .tar.gz); mkdir -p "$UP/$n"; printf '#!/bin/sh\necho the new one\n' >"$UP/$n/hako"; tar czf "$to" -C "$UP" "$n";;
esac
CURL
chmod +x "$T/up/as/curl"; cp "$BIN" "$T/up/bin/hako"
up() { : >"$T/up/log"; HOME="$T/h0" PATH="$T/up/as:$PATH" UP="$T/up" SUM=$1 "$T/up/bin/hako" --update >"$T/up/out" 2>&1; echo $?; }
beside() { ls -A "$T/up/bin" | grep -vc '^hako$'; }
if [ "$(id -u)" != 0 ]; then                             # root may write anywhere
	chmod 555 "$T/up/bin"; r=$(up x); chmod 755 "$T/up/bin"
	[ "$r" = 1 ] && grep -q 'cannot write in' "$T/up/out" && [ ! -s "$T/up/log" ] && ok "--update says it may not write there before it fetches anything" || no "--update in a folder it may not write: $r, $(tail -1 "$T/up/out")"
fi
r=$(up 0000000000000000000000000000000000000000000000000000000000000000)
[ "$r" = 1 ] && cmp -s "$BIN" "$T/up/bin/hako" && [ "$(beside)" = 0 ] && ok "one that is not what its checksum says changes nothing" || no "a wrong checksum: $r, $(beside) left beside it, $(tail -1 "$T/up/out")"
r=$(up 89d0952c040824e6835f06dc1e8f8df52b06f88df8629b6aa221196ca73d27c0)
[ "$r" = 0 ] && [ "$("$T/up/bin/hako")" = "the new one" ] && [ "$(beside)" = 0 ] && [ "$(grep -c '^drwx------.* \.hako-update-' "$T/up/log")" = 2 ] \
	&& ok "it is unpacked beside the old one, where nobody else can enter, and takes its place" || no "--update: $r, $(tail -1 "$T/up/out"), in $(tail -1 "$T/up/log")"

start
c=$(curl -s -D "$T/fh" -o "$T/fb" -w '%{http_code}' "$U/frame.html"); n=$(curl -s "$U/api/state" | grep -c '"frame"')
if grep -q HAKO_WEB_HAVE_FRAME hako_web.h 2>/dev/null; then
	[ "$c" = 200 ] && [ "$n" = 1 ] && grep -q '^Content-Security-Policy: sandbox allow-scripts; frame-ancestors' "$T/fh" && grep -q hako-frame "$T/fb" \
		&& ok "a web page of the folder has a frame of its own to run in, shut off" || no "/frame.html: $c, named in state $n times"
else
	[ "$c" = 404 ] && [ "$n" = 0 ] && ok "no frame for a web page in this build, and none promised" || no "/frame.html: $c, named in state $n times"
fi
# 12-22: a page whose stream broke asks from the last event it had (SSE's Last-Event-ID) and
# gets only what it missed; the first event says which it gets and how much of it is the past
from() { curl -s -N --max-time 1 -H "Last-Event-ID: $1" "$U/api/events" >"$T/ev3" 2>/dev/null; sed -n 's/^data: //p' "$T/ev3" | head -1; }
slash ':say one'; slash ':say two'; slash ':say three'; sleep 0.6
n=$(grep -c '^id: ' "$T/ev"); id=$(grep '^id: ' "$T/ev" | sed -n "$((n - 2))p" | cut -c5-)
[ "$n" -ge 3 ] && [ "$(grep '^id: ' "$T/ev" | sort -u | wc -l | tr -d ' ')" = "$n" ] && ok "each event has a number of its own" || no "events without numbers ($n)"
w=$(from "$id"); k=$(grep -c '^id: ' "$T/ev3")
[ "$w" = '{"type":"resumed","n":2}' ] && [ "$k" = 2 ] && ok "asked from an event, only the two after it come" || no "asked from $id: $w and $k events"
w=$(from "$(echo "$id" | sed 's/^......../00000000/')"); k=$(grep -c '^id: ' "$T/ev3")
case $w in '{"type":"replay","n":'"$k"'}') ok "a number from another hako starts over: all $k";; *) no "another hako's number: $w, $k events";; esac
case $(sed -n 's/^data: //p' "$T/ev" | head -1) in '{"type":"replay","n":'*) ok "and so does a page's first connection";; *) no "the first event does not say replay";; esac
curl -s -o /dev/null -X POST "$U/api/reset"; sleep 0.4          # the ring cleared: what came between is gone
w=$(from "$id"); case $w in '{"type":"replay"'*) ok "and one from before the ring was cleared";; *) no "resumed over a cleared ring: $w";; esac
r=$(curl -s -X POST --data a "$U/api/approve")
case $r in *false*) ok "an answer with nothing waiting is refused";; *) no "stale answer accepted: $r";; esac
slash ':theme'; sleep 0.6
grep -q '"type":"choice_request"' "$T/ev" && ok "a picker emits choice_request" || no "no choice_request"
case $(curl -s "$U/api/state") in *'"awaiting_answer":1'*) ok "state reports the pending answer";; *) no "awaiting_answer not set";; esac
case $(curl -s -X POST --data 2 "$U/api/approve") in *true*) ok "the answer is taken";; *) no "the answer was refused";; esac
sleep 0.5
grep -q '"type":"choice_decision"' "$T/ev" && ok "choice_decision is pushed" || no "no choice_decision"
slash ':help'; sleep 0.8
[ "$(dones)" -ge 2 ] && ok "the next command runs after the pick" || no "wedged after the pick"
finish

start
slash ':provider'; sleep 0.6
curl -s -o /dev/null -X POST "$U/api/stop"; sleep 0.4
slash ':help'; sleep 0.8
[ "$(dones)" -ge 2 ] && ok "stop releases an unanswered picker" || no "stop did not unpark the picker"
case $(curl -s "$U/api/state") in *'"awaiting_answer":0'*) ok "nothing pending after stop";; *) no "awaiting_answer still set";; esac
finish

# Another site must not be able to drive the agent. The Origin check matched
# prefixes, so http://127.0.0.1.evil.example passed; and a DNS-rebinding page
# (Host: its own name) could read with a plain GET.
code() { curl -s -o /dev/null -w '%{http_code}' "$@"; }
start
[ "$(code -X POST -H 'Origin: http://127.0.0.1.evil.example' --data ':usage' "$U/api/slash")" = 403 ] \
	&& ok "a look-alike origin cannot post" || no "a look-alike origin was accepted"
[ "$(code -X POST -H 'Origin: http://localhost.evil.example' --data ':usage' "$U/api/slash")" = 403 ] \
	&& ok "localhost.<anything> cannot post" || no "localhost.<anything> was accepted"
[ "$(code -H 'Host: evil.example' "$U/api/state")" = 403 ] \
	&& ok "a rebinding Host cannot read" || no "a rebinding Host could read"
[ "$(code -X POST -H "Origin: http://127.0.0.1:$P" --data ':usage' "$U/api/slash")" = 200 ] \
	&& ok "the page's own origin still posts" || no "the page's own origin was refused"
[ "$(code -X POST -H 'Origin: http://192.168.1.20:8787' --data ':usage' "$U/api/slash")" = 200 ] \
	&& ok "a LAN origin (phone over --lan) still posts" || no "a LAN origin was refused"
finish

# The page compiled in (make WEB=1) is stored gzipped and sent as is: a third of
# the bytes in the binary, no inflate code. A client that does not ask for gzip
# is told how, not handed bytes it cannot read.
start
if [ "$(code "$U/")" = 503 ]; then
	ok "no page compiled in, page checks skipped (make WEB=1 test-serve runs them)"
else
	curl -s -D "$T/hd" -o "$T/page" -H 'Accept-Encoding: gzip, deflate, br' "$U/"
	grep -qi '^Content-Encoding: gzip' "$T/hd" && ok "the page goes out gzipped" || no "the page went out without Content-Encoding: gzip"
	gzip -dc <"$T/page" 2>/dev/null | grep -q '<title>hako</title>' && ok "and it unzips to the studio page" || no "the gzipped page did not unzip to the studio page"
	[ "$(code "$U/")" = 406 ] && ok "a client that takes no gzip gets 406" || no "a client that takes no gzip was sent the page"
fi
finish

# With --token, a tunnel's https origin is fine once the token cookie is shown.
rm -rf "$T/h" "$T/p"; mkdir -p "$T/h" "$T/p"
HOME="$T/h" "$BIN" --serve --port $P --token t0ken42 --dir "$T/p" </dev/null >"$T/serve.out" 2>&1 &
pid=$!; i=0; until curl -s -o /dev/null "$U/" || [ $i -ge 50 ]; do sleep 0.1; i=$((i+1)); done
[ "$(code -X POST -H 'Origin: https://abc.trycloudflare.com' -H 'Cookie: hako_token=t0ken42' --data ':usage' "$U/api/slash")" = 200 ] \
	&& ok "a tunnelled page with the token can post" || no "a tunnelled page with the token was refused"
[ "$(code -X POST -H 'Origin: https://abc.trycloudflare.com' --data ':usage' "$U/api/slash")" = 401 ] \
	&& ok "and without the token it cannot" || no "a tunnelled page without the token got in"
[ "$(code -H 'Host: x.ts.net' -H 'Tailscale-User-Login: stranger@example.com' "$U/api/state")" = 401 ] \
	&& ok "a made-up tailscale identity cannot read" || no "a forged Tailscale-User-Login got in"
kill $pid 2>/dev/null; wait $pid 2>/dev/null

# --token means reachable from another device (the relay, LAN): every tool asks,
# even with auto mode in the rc, an "always" answer counts once, nothing widens
# permissions, and the folder routes stay inside the folder it was started in.
FAKE=$(cd "$(dirname "$0")" && pwd)/tty/fakehakm.py
rm -rf "$T/h" "$T/p"; mkdir -p "$T/h/.hako/models/hako-sho" "$T/p" "$T/out"
echo fake >"$T/h/.hako/models/hako-sho/hako-sho.mlf2"
printf 'ai_provider=mithraeum\nai_model=hako-sho\nshow_splash=0\nai_auto_approve=1\n' >"$T/h/.hakorc"
K='Cookie: hako_token=t0ken42'
HOME="$T/h" HAKO_HAKM="$FAKE" FAKE_LOG="$T/fake.log" "$BIN" --serve --port $P --token t0ken42 --dir "$T/p" </dev/null >"$T/serve.out" 2>&1 &
pid=$!; i=0; until curl -s -o /dev/null -H "$K" "$U/api/state" || [ $i -ge 50 ]; do sleep 0.1; i=$((i+1)); done
curl -s -N -H "$K" "$U/api/events" >"$T/ev" 2>/dev/null &
cp=$!; sleep 0.3
post() { curl -s -H "$K" -X POST --data "$2" "$U/api/$1"; }
# wait (up to 10 s) for at least $2 lines matching $1: a fixed sleep lost the race
# on a slow machine (arm64 under qemu) and read "no request" as "ran without asking"
evn() { i=0; until [ "$(grep -c "$1" "$T/ev")" -ge "$2" ] || [ $i -ge 100 ]; do sleep 0.1; i=$((i+1)); done; }
case $(curl -s -H "$K" "$U/api/state") in *'"remote":1'*'"yolo":0'*) ok "state says remote, auto off";; *) no "state did not report remote";; esac
grep -q ':mode auto' "$T/serve.out" && ! grep -q 'ignored' "$T/serve.out" && ok "the start text says auto can be picked on the page" || no "the start text says auto is ignored"
d0=$(dones); post prompt 'TOOL list it' >/dev/null; evn '"type":"tool_request"' 1
[ "$(grep -c '"type":"tool_request"' "$T/ev")" = 1 ] && ok "auto mode from the rc still asks" || no "a tool ran without asking"
post approve a >/dev/null; evn '"type":"done"' $((d0 + 1))
post prompt 'TOOL again' >/dev/null; evn '"type":"tool_request"' 2
[ "$(grep -c '"type":"tool_request"' "$T/ev")" = 2 ] && ok "\"always\" counted once" || no "\"always\" was remembered for a remote device"
post approve n >/dev/null; sleep 0.8
for c in ':auto on' ':mode' ':trust' ':remote'; do
	n0=$(grep -c 'only the desktop terminal' "$T/ev"); post slash "$c" >/dev/null; sleep 0.4
	[ "$(grep -c 'only the desktop terminal' "$T/ev")" -gt "$n0" ] && ok "refused: $c" || no "a remote device ran $c"
done
case $(curl -s -H "$K" "$U/api/state") in *'"yolo":0'*) ok "still not auto";; *) no "auto mode came on";; esac
# a device that approves every call may stop being asked, and say so again
post slash ':mode auto' >/dev/null; sleep 0.4
case $(curl -s -H "$K" "$U/api/state") in *'"yolo":1'*) ok ":mode auto from a device holds";; *) no ":mode auto from a device did nothing";; esac
post slash ':mode ask' >/dev/null; sleep 0.4
case $(curl -s -H "$K" "$U/api/state") in *'"yolo":0'*) ok ":mode ask ends it";; *) no ":mode ask left auto on";; esac
# mid-turn: the queue drains between turns, so :mode auto once waited behind the very approval it was for
d0=$(dones); post prompt 'TOOL mid' >/dev/null; evn '"type":"tool_request"' 3
post slash ':mode auto' >/dev/null; evn '"type":"done"' $((d0 + 1))
[ "$(dones)" -gt "$d0" ] && ok ":mode auto mid-turn allows the waiting call" || no ":mode auto waited for the turn to end"
grep -q '"type":"tool_decision".*"answer":"y"' "$T/ev" && ok "and the device hears it allowed" || no "no tool_decision for the mode switch"
post slash ':mode ask' >/dev/null; sleep 0.4
# steering: said while the tools ran, read by the same turn at its next step, in the tool results' message
case $(curl -s -H "$K" "$U/api/state") in *'"steer"'*) ok "state offers steer";; *) no "no steer cap";; esac
d0=$(dones); post prompt 'TOOL steer' >/dev/null; evn '"type":"tool_request"' 4
post steer 'also STEERED please' >/dev/null; post approve y >/dev/null; evn '"type":"done"' $((d0 + 1))
grep -q '(sent while you were working) also STEERED please' "$T/fake.log" && ok "a steer reaches the model in the same turn" || no "the model never saw the steer"
[ "$(dones)" = $((d0 + 1)) ] && ok "and needs no turn of its own" || no "the steer ran as a turn of its own"
[ "$(grep -c '"role":"user","text":"also STEERED please"' "$T/ev")" = 1 ] && ok "devices see it said once, where it was read" || no "no user message for the steer"
# :say, a line between the people on the chat: a page draws it as one (it was only in the log)
post slash ':say hello people' >/dev/null; evn '"role":"chat"' 1
grep -q '"type":"message","role":"chat","by":"[^"]*","text":"hello people"' "$T/ev" && ok ":say reaches the page as a chat line" || no ":say never reached the page"
# 12-05: a page whose connection dropped mid-request asks again with the same id, not
# knowing if the first arrived (a message sent as the network dropped was lost): it runs once
d0=$(dones)
curl -s -H "$K" -H 'X-Hako-Once: chaos-test-0001' -X POST --data 'ONCE please' "$U/api/prompt" >/dev/null
r2=$(curl -s -H "$K" -H 'X-Hako-Once: chaos-test-0001' -X POST --data 'ONCE please' "$U/api/prompt")
evn '"type":"done"' $((d0 + 1)); sleep 0.8
case "$r2" in *'"again":true'*) ok "a request asked again with its id is answered, not run";; *) no "the same request id ran twice ($r2)";; esac
[ "$(grep -c '"role":"user","text":"ONCE please"' "$T/ev")" = 1 ] && ok "and the message is in the chat once" || no "the message went in twice"
[ "$(dones)" = $((d0 + 1)) ] && ok "one turn for it" || no "two turns for one message"
# one no tool round took (the turn stopped): the next prompt, not lost
d0=$(dones); post prompt 'TOOL left' >/dev/null; evn '"type":"tool_request"' 5
post steer 'LEFTOVER line' >/dev/null; post stop >/dev/null; evn '"type":"done"' $((d0 + 2))
[ "$(dones)" -ge $((d0 + 2)) ] && grep -q '^\[user\] LEFTOVER line$' "$T/fake.log" && ok "a steer the turn never read runs next" || no "a steer was lost when the turn stopped"
# 12-23: a stop at an approval left the reply's next call to be asked about; and one pressed
# with nothing running stayed set, so the next prompt ended with nothing said or done
a0=$(grep -c '"type":"tool_request"' "$T/ev"); d0=$(dones)
post prompt 'BATCH [["list_dir",{"path":"."}],["read_file",{"path":"a.txt"}]]' >/dev/null
evn '"type":"tool_request"' $((a0 + 1)); post stop >/dev/null; evn '"type":"done"' $((d0 + 1)); sleep 0.3
[ "$(grep -c '"type":"tool_request"' "$T/ev")" = $((a0 + 1)) ] && [ "$(dones)" = $((d0 + 1)) ] \
	&& ok "a stop at an approval asks about none of the reply's other calls" || no "after a stop the reply's next call was asked about"
r0=$(grep -c '"type":"delta"' "$T/ev"); d0=$(dones); post stop >/dev/null; sleep 0.2
post prompt 'TOOL after a stop' >/dev/null; evn '"type":"tool_request"' $((a0 + 2)); post approve y >/dev/null; evn '"type":"done"' $((d0 + 1))
[ "$(grep -c '"type":"tool_request"' "$T/ev")" = $((a0 + 2)) ] && [ "$(grep -c '"type":"delta"' "$T/ev")" -gt "$r0" ] \
	&& ok "a stop with nothing running leaves the next prompt alone" || no "a stop pressed at rest ended the next prompt"
st=$(curl -s -H "$K" "$U/api/state")
case $st in *'"places","'*|*'"find","'*) no "a remote device is offered places or find";;
	*'"places":[]'*) ok "no places or find offered remotely";; *) no "places listed for a remote device";; esac
case $(post open "$T") in *false*) ok "cannot open a folder outside";; *) no "opened a folder outside the root";; esac
case $(post mkdir "$T/out/x") in *false*) ok "cannot mkdir outside";; *) no "made a folder outside the root";; esac
case $(post mkdir "sub") in *true*) ok "can mkdir inside";; *) no "mkdir inside was refused";; esac
case $(curl -s -H "$K" "$U/api/dirs?path=/") in *"\"path\":\"$(cd "$T/p" && pwd -P)\""*) ok "listing / shows the root instead";; *) no "listed outside the root";; esac
post prompt 'hello' >/dev/null; sleep 1.5
grep -q '"type":"delta"' "$T/ev" && ok "a headless reply streams as deltas" || no "no deltas from a headless turn"
d=$(grep -n '"type":"delta"' "$T/ev" | tail -1 | cut -d: -f1); m=$(grep -n '"role":"ai"' "$T/ev" | tail -1 | cut -d: -f1)
[ -n "$d" ] && [ -n "$m" ] && [ "$d" -lt "$m" ] && ok "and the finished message follows them" || no "a delta arrived after the finished message"
# 11-19: a local model's tool call starts with "<": the page drew it as reply text until the call showed
grep '"type":"delta"' "$T/ev" | grep -q '<\|\\u003c' && no "the start of a tool tag reached the page as reply text" || ok "no part of a tool tag reaches the page as reply text"
# 12-21: an edit that runs unasked shows a page what it changed, as the terminal does under
# "wrote" (studio and hake saw "wrote" alone); an asked one shows it with the question only.
# Writes want the folder trusted, as someone at this machine would have done
rp=$(cd "$T/p" && pwd -P); td="$T/h/.hako/projects/$(echo "$rp" | tr / -)"; mkdir -p "$td"; echo granted=1 >"$td/trust"
post slash ':mode auto' >/dev/null; sleep 0.4
d0=$(dones); post prompt 'SUBWRITE please' >/dev/null; evn '"type":"done"' $((d0 + 1))
te=$(grep '"type":"tool_end"' "$T/ev" | tail -1)
case $te in *'"display":"wrote '*'","diff":"    + from the subagent'*) ok "an auto-mode edit's tool_end carries its diff";;
	*) no "the auto-mode edit's tool_end had no diff: $(echo "$te" | cut -c1-160)";; esac
# 12-22: a reply over 4 KB went out cut, and a page put the cut copy in place of what it had
# streamed whole; a command over 1 KB was asked about with its end left off
d0=$(dones); post prompt 'BIGREPLY please' >/dev/null; evn '"type":"done"' $((d0 + 1))
n=$(grep '"role":"ai"' "$T/ev" | tail -1 | grep -o 'Paragraph [0-9]*' | wc -l | tr -d ' ')
[ "$n" = 120 ] && ok "a 10 KB reply's finished message is whole" || no "the finished message has $n of 120 paragraphs"
# and what a page sends reaches the model, and the saved chat, as it was typed: it went in with
# its JSON escapes on, a line break as \n and a quote as \", and read so once the chat was reopened
say=$(printf 'say "hi" to C:\\new\nand \303\251\there')
d0=$(dones); post prompt "$say" >/dev/null; evn '"type":"done"' $((d0 + 1))
[ "$(grep -A1 '^\[user\] say ' "$T/fake.log" | head -2)" = "[user] $say" ] && ok "a prompt with quotes and a line break reaches the model as typed" || no "the model got: $(grep -A1 '^\[user\] say ' "$T/fake.log" | head -2)"
sid=$(curl -s -H "$K" "$U/api/state" | sed 's/.*"session":"\([^"]*\)".*/\1/')
case $(curl -s -H "$K" "$U/api/history?id=$sid") in *'"content":"say \"hi\" to C:\\new\nand '*) ok "and is kept so in the chat";; *) no "the saved chat has it escaped twice";; esac
d0=$(dones); awk 'BEGIN { for (i = 0; i < 50000; i++) printf "w%05d ", i }' >"$T/much"     # 350 KB
r=$(curl -s -H "$K" -X POST --data-binary "@$T/much" "$U/api/prompt"); evn '"type":"done"' $((d0 + 1))
[ "$(dones)" -gt "$d0" ] && grep -q '"role":"system".*over 256 KB' "$T/ev" && ok "one too long to take is said to be, and the page stops waiting" || no "a 350 KB prompt went nowhere without a word ($r)"
post slash ':mode ask' >/dev/null; sleep 0.4
d0=$(dones); n0=$(grep -c '"type":"tool_request"' "$T/ev"); post prompt 'BIGCMD please' >/dev/null; evn '"type":"tool_request"' $((n0 + 1))
grep '"type":"tool_request"' "$T/ev" | tail -1 | grep -q 'rm THE-END"' && ok "a 3 KB command is asked about whole, its end too" || no "the question left off the command's end"
post approve n >/dev/null; evn '"type":"done"' $((d0 + 1))
post slash ':mode auto' >/dev/null; sleep 0.4
# 12-22: a reply's ![chart](chart.png) is the file itself, by its bytes, from inside the project
printf '\211PNG\r\n\032\nrest' >"$T/p/chart.png"; printf 'KEY=FAKE\n' >"$T/p/notes.png"; printf '\211PNG\r\n\032\nout' >"$T/out/o.png"
media() { curl -s -o "$T/m" -w '%{http_code} %{content_type}' -H "$K" "$U/api/media?path=$1"; }
[ "$(media chart.png)" = "200 image/png" ] && cmp -s "$T/m" "$T/p/chart.png" && ok "a picture in the project comes as it is" || no "the picture did not come: $(media chart.png)"
case "$(media notes.png) $(media ../out/o.png) $(media "$T/out/o.png") $(media nothing.png)" in *200*) no "media sent what it should not";; *) ok "not a file that only has a picture's name, nor one outside, nor none";; esac
m=$(curl -s -H "$K" --data-binary "@$T/p/chart.png" "$U/api/image")
pic() { curl -s -o "$T/m" -w '%{http_code} %{content_type}' -H "$K" "$U/api/media?image=$1"; }
case "$m" in *'[image #1]'*) [ "$(pic 1)" = "200 image/png" ] && cmp -s "$T/m" "$T/p/chart.png" && ok "a picture of the chat comes by its number" || no "the chat's picture did not come: $(pic 1)";; *) no "no number for the picture: $m";; esac
case "$(pic 2) $(pic 0) $(pic -1) $(pic ../1) $(pic 1x/../../state)" in *200*text*|*200*octet*) no "a number brought something else";; *) ok "and nothing else does";; esac
now=$(date +%s); touch -t 202001010000 "$T/p/chart.png"
case "$(media "chart.png&since=$((now - 60))&until=$now")" in *200*) no "an old picture passed for one just made";; *) touch "$T/p/chart.png"; now=$(date +%s)
	[ "$(media "chart.png&since=$((now - 60))&until=$now")" = "200 image/png" ] && ok "asked if a turn made it, only when it did" || no "a picture just made was refused";; esac
[ "$(curl -s -o /dev/null -w '%{http_code}' "$U/api/media?path=chart.png")" != 200 ] && ok "nor without the token" || no "media came without the token"
# a phone's list of the folder opened a letter as an empty page: &text=1 sends a file of words
# as text, and still nothing that is not words, nor from outside
printf 'dear Mina\nthe pump is back\n' > "$T/p/letter.md"; printf 'ab\000cd' > "$T/p/blob.md"
[ "$(media "letter.md&text=1")" = "200 text/plain; charset=utf-8" ] && cmp -s "$T/m" "$T/p/letter.md" && ok "a file of words comes as text when asked for so" || no "the letter did not come: $(media "letter.md&text=1")"
case "$(media letter.md) $(media "blob.md&text=1") $(media "../out/o.png&text=1") $(media "$T/h/.hako/credentials&text=1")" in *text/plain*) no "text sent what it should not";; *) ok "only when asked, only words, only from the project";; esac
printf '%%PDF-1.7\n\000\377\376rest' > "$T/p/report.pdf"; : > "$T/p/empty.csv"
[ "$(media "report.pdf&save=1")" = "200 application/octet-stream" ] && cmp -s "$T/m" "$T/p/report.pdf" && ok "a PDF comes whole when it is to be saved" || no "the PDF did not come: $(media "report.pdf&save=1")"
[ "$(media "empty.csv&save=1")" = "200 application/octet-stream" ] && [ ! -s "$T/m" ] && ok "so does an empty file" || no "the empty file did not come: $(media "empty.csv&save=1")"
case "$(media report.pdf) $(media "report.pdf&text=1") $(media "../out/o.png&save=1") $(media "$T/h/.hako/credentials&save=1") $(media "nothing.pdf&save=1") $(media ".&save=1")" in *200*) no "a file came that should not";; *) ok "only when asked, only one that is there, only from the project";; esac
case "$(curl -s -H "$K" "$U/api/state")" in *'"trusted":1'*) ok "state says that the folder is trusted";; *) no "state does not say whether the folder is trusted";; esac
# 12-26: a device may begin another session in a folder a terminal shares, and end that one.
# Not here: nothing is shared by a relay, and this hako is nobody's second
case "$(curl -s -X POST -H "$K" "$U/api/spawn")$(curl -s -X POST -H "$K" "$U/api/end")" in '{"ok":false}{"ok":false}') ok "no second session where nothing is shared, and no page ends a hako it did not begin";; *) no "spawn or end was taken: $(curl -s -X POST -H "$K" "$U/api/spawn")";; esac
case "$(curl -s -H "$K" "$U/api/state")" in *'"spawn"'*|*'"end"'*|'') no "state offers a second session here, or hako is gone";; *) ok "and it runs on, offering neither";; esac
[ "$(curl -s -o /dev/null -w '%{http_code}' -X POST "$U/api/spawn")" = 401 ] || [ "$(curl -s -o /dev/null -w '%{http_code}' -X POST "$U/api/spawn")" = 403 ] && ok "nor is it asked without the token" || no "spawn without the token: $(curl -s -o /dev/null -w '%{http_code}' -X POST "$U/api/spawn")"
HOME="$T/h" "$BIN" --linked 'a;b/../c' </dev/null >/dev/null 2>&1; [ $? = 2 ] && ok "--linked takes only the name hako itself makes" || no "--linked took a strange name"
post slash ':mode ask' >/dev/null; sleep 0.4
d0=$(dones); n0=$(grep -c '"type":"tool_request"' "$T/ev"); post prompt 'QWENXML please' >/dev/null; evn '"type":"tool_request"' $((n0 + 1))
grep '"type":"tool_request"' "$T/ev" | tail -1 | grep -q '"diff":"    + print' && ok "asked, the edit's diff rides the question" || no "the question had no diff"
post approve y >/dev/null; evn '"type":"done"' $((d0 + 1))
te=$(grep '"type":"tool_end"' "$T/ev" | tail -1)
case $te in *'"display":"wrote '*'"diff"'*) no "the diff came twice, with the question and the result";;
	*'"display":"wrote '*) ok "and not again with the result";; *) no "the asked edit did not run: $(echo "$te" | cut -c1-160)";; esac
kill $cp $pid 2>/dev/null; wait $cp $pid 2>/dev/null

# DESIGN 2026-10-29 §4: the optional state fields, and a rename that reaches the page
printf 'theme=nord\nstudio.theme=washi\n' > "$T/rc"
start
st=$(curl -s "$U/api/state")
case $st in *'"commands":[{"n":"help","p":":","c":"app"'*'"n":"compact","p":"/"'*) ok "state carries the command table, : and /";; *) no "no commands in state";; esac
case $st in *'"theme":"nord"'*) ok "state names the theme";; *) no "state has no theme: $st";; esac
case $(curl -s "$U/api/state?for=studio") in *'"theme":"washi"'*) ok "?for=studio gets studio.theme";; *) no "studio.theme not resolved";; esac
grep -q '"type":"init".*"theme":"washi"' "$T/ev" && ok "the page's init event names studio.theme too, not hako's own" || no "init sent hako's theme to the page: $(grep -o '"type":"init".\{0,0\}' "$T/ev" | head -1)$(grep -o '"theme":"[^"]*"' "$T/ev" | head -1)"
case $st in *'"session_name":""'*'"voice":0'*) ok "session_name and voice are there";; *) no "no session_name/voice";; esac
slash ':name pumpkin'; sleep 0.6
grep -q '"type":"state".*"session_name":"pumpkin"' "$T/ev" && ok ":name emits state with the name" || no ":name did not emit state"
case $(curl -s "$U/api/state") in *'"session_name":"pumpkin"'*) ok "and state keeps it";; *) no "state lost the name";; esac
case $st in *'"mode":"ask","shared":false'*) ok "state has mode and shared";; *) no "no mode/shared in state";; esac
n0=$(grep -c '"role":"system"' "$T/ev")
curl -s -o /dev/null -X POST --data ':name quiet one' "$U/api/cmd"; sleep 0.6
case $(curl -s "$U/api/state") in *'"session_name":"quiet one"'*) ok "/api/cmd runs the command";; *) no "/api/cmd did not rename";; esac
[ "$(grep -c '"role":"system"' "$T/ev")" = "$n0" ] && ! grep -q '"text":":name quiet' "$T/ev" && ok "and says nothing in the chat" || no "/api/cmd echoed into the chat"
finish

# the chat list: all of a long history, newest first, with pins and the archive kept by hako
start
S=$(ls -d "$T"/h/.hako/projects/*-p/ | head -1)sessions; mkdir -p "$S"   # the --dir folder's project, not the one hako was started from (that one sorts first on CI)
i=10; while [ $i -lt 80 ]; do
	printf '{"role":"user","content":"chat %s"}\n' $i >"$S/c$i.jsonl"
	n=$((i - 10)); touch -t 20260101$(printf %02d%02d $((12 + n / 60)) $((n % 60))) "$S/c$i.jsonl"; i=$((i+1))   # a real minute: GNU touch refuses 12:65
done
l=$(curl -s "$U/api/sessions")
[ "$(printf %s "$l" | grep -o '"id":"c[0-9]*"' | wc -l | tr -d ' ')" = 70 ] && ok "all 70 chats are listed" || no "the list stopped short: $(printf %s "$l" | grep -o '"id":"c' | wc -l)"
case $l in *'"sessions":[{"id":"c79"'*) ok "newest first";; *) no "not newest first: $(printf %s "$l" | cut -c1-160)";; esac
post() { curl -s -X POST --data "$2" "$U/api/session/$1"; }
case $(post mark "$(printf 'c42\npinned')") in *true*) ok "a chat can be pinned";; *) no "pin refused";; esac
case $(post mark "$(printf 'c43\narchived')") in *true*) ok "and archived";; *) no "archive refused";; esac
row() { curl -s "$U/api/sessions" | grep -o "{\"id\":\"$1\"[^}]*}"; }
case $(row c42) in *'"mark":"pinned"'*) ok "the list carries the pin";; *) no "no pin in the list";; esac
case $(row c43) in *'"mark":"archived"'*) ok "and the archive";; *) no "no archive in the list";; esac
case $(row c44) in *'"mark"'*) no "an unmarked chat has a mark";; '{"id":"c44"'*) ok "an unmarked chat has none";; *) no "c44 missing";; esac
case $(post mark "$(printf 'c42\nweird')") in *false*) ok "an unknown mark is refused";; *) no "took an unknown mark";; esac
case $(post mark "$(printf 'nope\npinned')") in *false*) ok "a chat that does not exist gets no mark";; *) no "marked a missing chat";; esac
printf 'c42\n' | curl -s -o /dev/null -X POST --data-binary @- "$U/api/session/mark"   # $(...) would drop the newline
case $(row c42) in *'"mark"'*) no "unpin left the mark";; '{"id":"c42"'*) ok "an empty mark unpins";; *) no "c42 missing";; esac
post delete c43 >/dev/null
[ ! -e "$S/c43.mark" ] && ok "delete takes the mark with it" || no "delete left c43.mark"
case $(curl -s "$U/api/state") in *'"mark"'*) ok "state lists the mark cap";; *) no "no mark cap";; esac
finish
rm -f "$T/rc"
init=$(printf '{"type":"quit"}\n' | HOME="$T/h" "$BIN" --pipe 2>/dev/null | head -1)
case $init in *'"type":"init"'*'"commands":[{'*'"n":"theme"'*) ok "--pipe init carries the command table";; *) no "init has no commands: $init";; esac

# 12-05: a chat picked back up (hako --serve starting, a folder opened) is drawn on the
# page: hako marks where its rows belong (the page came up empty over a chat that went
# on), the list of every folder's chats has each folder by its own path, and a folder
# opens in a chat named with it (studio's list of every folder's chats)
rm -rf "$T/h" "$T/p" "$T/other-place"; mkdir -p "$T/h/.hako" "$T/p" "$T/other-place"
now=$(date +%s)
key() { (cd "$1" && pwd -P) | tr '/' '-'; }
KP=$(key "$T/p"); KO=$(key "$T/other-place")
mkdir -p "$T/h/.hako/projects/$KP/sessions" "$T/h/.hako/projects/$KO/sessions"
printf '{"role":"user","content":"an earlier question"}\n{"role":"assistant","content":"an earlier answer"}\n' >"$T/h/.hako/projects/$KP/sessions/aaaa0001.jsonl"
printf 'session_id=aaaa0001\nsession_started=%s\nsession_last_used=%s\nsession_turn_count=1\n' $((now - 600)) $((now - 60)) >"$T/h/.hako/projects/$KP/state"
printf '{"role":"user","content":"a chat elsewhere"}\n{"role":"assistant","content":"noted"}\n{"role":"user","content":"and more"}\n' >"$T/h/.hako/projects/$KO/sessions/bbbb0002.jsonl"
HOME="$T/h" "$BIN" --serve --port $P --dir "$T/p" </dev/null >"$T/serve.out" 2>&1 &
pid=$!; i=0; until curl -s -o /dev/null "$U/api/state" || [ $i -ge 50 ]; do sleep 0.1; i=$((i+1)); done
curl -s -N "$U/api/events" >"$T/ev" 2>/dev/null &
cp=$!; sleep 0.5
grep -q '"type":"history","session":"aaaa0001","rows":2' "$T/ev" && ok "a chat picked back up at the start is marked for the page, with its rows" || no "no history mark at the start"
# a chat opened from the list: marked too, and what a page replays when it connects again
# starts at that mark (a phone back from sleep showed only what came after)
slash ':resume aaaa0001'; sleep 0.8
[ "$(grep -c '"type":"history","session":"aaaa0001"' "$T/ev")" -ge 2 ] && ok ":resume marks the chat for the page too" || no "no history mark on :resume"
curl -s -N --max-time 1 "$U/api/events" >"$T/ev2" 2>/dev/null
grep '^data:' "$T/ev2" | sed -n 2p | grep -q '"type":"history","session":"aaaa0001"' && ok "and a page connecting again replays from that mark" || no "a reconnect replays from before the resume: $(grep -m1 '^data:' "$T/ev2" | cut -c1-120)"
case $(curl -s "$U/api/state") in *'"historymark"'*) ok "state offers historymark";; *) no "no historymark cap";; esac
# 12-22: a row over 256 KB (a big paste, a file written in one call) was cut where the buffer
# ended, and the page could not read the chat at all; nor may a row half written break it
python3 -c 'import json,sys
w = lambda r, c: json.dumps({"role": r, "content": c}) + "\n"
sys.stdout.write(w("user", "a \"long\" line\n" * 40000) + w("assistant", "read it") + "{\"role\":\"user\",\"content\":\"half")' >"$T/h/.hako/projects/$KP/sessions/cccc0003.jsonl"
big=$(curl -s "$U/api/history?id=cccc0003" | python3 -c 'import json,sys
m = json.load(sys.stdin)["messages"]; print(len(m), len(m[0]["content"]), m[1]["content"])' 2>&1 | tail -1)
[ "$big" = "2 560000 read it" ] && ok "a chat with a very long row comes whole" || no "a chat with a very long row: $big"
RP=$(cd "$T/p" && pwd -P); RO=$(cd "$T/other-place" && pwd -P)
all=$(curl -s "$U/api/sessions?all=1")
case $all in *'"folders":[{"dir":"'"$RP"'","name":"p","here":true'*) ok "every folder's chats: this folder first, by its path";; *) no "this folder not first: $(printf %s "$all" | cut -c1-200)";; esac
case $all in *'"dir":"'"$RO"'","name":"other-place","here":false,"chats":[{"id":"bbbb0002","title":"a chat elsewhere"'*) ok "and another folder by its real path (the - in its name kept)";; *) no "the other folder: $(printf %s "$all" | cut -c1-300)";; esac
case $(curl -s "$U/api/state") in *'"allchats"'*) ok "state offers allchats";; *) no "no allchats cap";; esac
printf '%s\nbbbb0002' "$RO" | curl -s -o /dev/null -X POST --data-binary @- "$U/api/open"; sleep 1
case $(curl -s "$U/api/state") in *'"session":"bbbb0002"'*) ok "a folder opens in the chat named with it";; *) no "the folder opened in another chat";; esac
grep -q '"type":"history","session":"bbbb0002","rows":3' "$T/ev" && ok "and that chat is marked for the page" || no "no history mark for the chat opened"
case $(printf '%s\n../x' "$RO" | curl -s -X POST --data-binary @- "$U/api/open") in *false*) ok "a chat name that is not one is refused";; *) no "took ../x as a chat";; esac
slash ':session new'; sleep 0.8
curl -s -N --max-time 1 "$U/api/events" >"$T/ev2" 2>/dev/null
grep -q '"session":"aaaa0001"\|"session":"bbbb0002"\|"type":"history"' "$T/ev2" && no "a new chat's replay still has the old chats" || ok "a new chat's replay has none of the old chats"
finish

# 11-25: over a ChatGPT sign-in the reply streams in small pieces, and a "<t" sent
# before "ool" arrived reached the phone as a row of its own ("HAKO <")
GP=${HAKO_TEST_GPORT:-18913}
python3 "$(cd "$(dirname "$0")" && pwd)/tty/fakechatgpt.py" $GP "$T/gpt.log" &
gpid=$!
# the fake listening before hako asks it: a cold python lost that race once in a gate run (12-05)
i=0; until python3 -c "import socket; socket.create_connection(('127.0.0.1', $GP), 0.2)" 2>/dev/null || [ $i -ge 50 ]; do sleep 0.1; i=$((i+1)); done
rm -rf "$T/h" "$T/p"; mkdir -p "$T/h/.hako" "$T/p"
printf 'ai_provider=openai\nai_model=gpt-5.5\nai_endpoint=http://127.0.0.1:%s/backend-api/codex\nshow_splash=0\nai_auto_approve=1\n' $GP >"$T/h/.hakorc"
jwt=$(python3 -c 'import base64,json
b=lambda o: base64.urlsafe_b64encode(json.dumps(o).encode()).decode().rstrip("=")
print("%s.%s.sig" % (b({"alg":"none"}), b({"exp":4102444800,"https://api.openai.com/auth":{"chatgpt_account_id":"acct-1"}})))')
printf 'ai_provider=openai\nai_oauth_provider=chatgpt\nai_api_key=%s\nai_oauth_refresh=r\nai_oauth_expires_at=4102444800\n' "$jwt" >"$T/h/.hako/state"
HOME="$T/h" "$BIN" --serve --port $P --dir "$T/p" </dev/null >"$T/serve.out" 2>&1 &
pid=$!; i=0; until curl -s -o /dev/null "$U/api/state" || [ $i -ge 50 ]; do sleep 0.1; i=$((i+1)); done
: >"$T/ev"
curl -s -N "$U/api/events" >"$T/ev" 2>/dev/null &
cp=$!; evup
curl -s -o /dev/null -X POST --data 'GPTTOOL' "$U/api/prompt"
i=0; until [ "$(dones)" -ge 1 ] || [ $i -ge 200 ]; do sleep 0.1; i=$((i+1)); done
grep '"type":"delta"' "$T/ev" | grep -q 'check what' && ok "a ChatGPT reply streams to the page" || no "no ChatGPT deltas reached the page"
grep '"type":"delta"' "$T/ev" | grep -q '<\|\\u003c' && no "the start of a ChatGPT tool tag reached the page as reply text" || ok "no part of a ChatGPT tool tag reaches the page"
# 12-21: the turn so far reaches the page as it goes, a call the moment it goes out
grep '"type":"usage"' "$T/ev" | grep -q '~' && ok "the page sees a call's size the moment it goes out" || no "no usage event as the call went out"
# its first call hako hangs up on at </tool> (no stop sequence on that API), before the
# count it would have sent: it counts at its estimated size, marked ~ (it went uncounted)
grep '"type":"done"' "$T/ev" | grep -q '"use":"2 calls [^"]*~' && ok "a call hung up on at its tool call counts, estimated (~)" || no "the turn's end left out the call hako hung up on: $(grep '"type":"done"' "$T/ev" | tail -1 | cut -c1-160)"
# a turn whose calls all say their count: real numbers, no ~
n0=$(dones); curl -s -o /dev/null -X POST --data 'hello' "$U/api/prompt"
i=0; until [ "$(dones)" -gt "$n0" ] || [ $i -ge 200 ]; do sleep 0.1; i=$((i+1)); done
grep '"type":"usage"' "$T/ev" | grep -v '~' | grep -q '"text":"[^"]' && ok "and the real count as the reply lands" || no "no usage event with the real count"
grep '"type":"done"' "$T/ev" | tail -1 | grep -q '"use":"[^"~]*"' && ok "and the turn's end carries it, no ~ when every call said" || no "the done event has no usage, or a ~ with nothing estimated"
finish; kill $gpid 2>/dev/null; wait $gpid 2>/dev/null

rm -rf "$T"
[ $fail = 0 ] && echo "RESULT: PASS" || { echo "RESULT: FAIL"; exit 1; }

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
	curl -s -N "$U/api/events" >"$T/ev" 2>/dev/null &
	cp=$!
	sleep 0.3
}
finish() { kill $cp $pid 2>/dev/null; wait $cp $pid 2>/dev/null; }
slash() { curl -s -o /dev/null -X POST --data "$1" "$U/api/slash"; }
dones() { grep -c '"type":"done"' "$T/ev"; }

start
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
# one no tool round took (the turn stopped): the next prompt, not lost
d0=$(dones); post prompt 'TOOL left' >/dev/null; evn '"type":"tool_request"' 5
post steer 'LEFTOVER line' >/dev/null; post stop >/dev/null; evn '"type":"done"' $((d0 + 2))
[ "$(dones)" -ge $((d0 + 2)) ] && grep -q '^\[user\] LEFTOVER line$' "$T/fake.log" && ok "a steer the turn never read runs next" || no "a steer was lost when the turn stopped"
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

# 11-25: over a ChatGPT sign-in the reply streams in small pieces, and a "<t" sent
# before "ool" arrived reached the phone as a row of its own ("HAKO <")
GP=${HAKO_TEST_GPORT:-18913}
python3 "$(cd "$(dirname "$0")" && pwd)/tty/fakechatgpt.py" $GP "$T/gpt.log" &
gpid=$!
rm -rf "$T/h" "$T/p"; mkdir -p "$T/h/.hako" "$T/p"
printf 'ai_provider=openai\nai_model=gpt-5.5\nai_endpoint=http://127.0.0.1:%s/backend-api/codex\nshow_splash=0\nai_auto_approve=1\n' $GP >"$T/h/.hakorc"
jwt=$(python3 -c 'import base64,json
b=lambda o: base64.urlsafe_b64encode(json.dumps(o).encode()).decode().rstrip("=")
print("%s.%s.sig" % (b({"alg":"none"}), b({"exp":4102444800,"https://api.openai.com/auth":{"chatgpt_account_id":"acct-1"}})))')
printf 'ai_provider=openai\nai_oauth_provider=chatgpt\nai_api_key=%s\nai_oauth_refresh=r\nai_oauth_expires_at=4102444800\n' "$jwt" >"$T/h/.hako/state"
HOME="$T/h" "$BIN" --serve --port $P --dir "$T/p" </dev/null >"$T/serve.out" 2>&1 &
pid=$!; i=0; until curl -s -o /dev/null "$U/api/state" || [ $i -ge 50 ]; do sleep 0.1; i=$((i+1)); done
curl -s -N "$U/api/events" >"$T/ev" 2>/dev/null &
cp=$!; sleep 0.3
curl -s -o /dev/null -X POST --data 'GPTTOOL' "$U/api/prompt"
i=0; until [ "$(dones)" -ge 1 ] || [ $i -ge 100 ]; do sleep 0.1; i=$((i+1)); done
grep '"type":"delta"' "$T/ev" | grep -q 'check what' && ok "a ChatGPT reply streams to the page" || no "no ChatGPT deltas reached the page"
grep '"type":"delta"' "$T/ev" | grep -q '<\|\\u003c' && no "the start of a ChatGPT tool tag reached the page as reply text" || ok "no part of a ChatGPT tool tag reaches the page"
finish; kill $gpid 2>/dev/null; wait $gpid 2>/dev/null

rm -rf "$T"
[ $fail = 0 ] && echo "RESULT: PASS" || { echo "RESULT: FAIL"; exit 1; }

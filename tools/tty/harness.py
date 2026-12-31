#!/usr/bin/env python3
"""pty harness for the terminal UI. Runs `hako` in a pseudo-terminal against
tools/tty/fakehakm.py, feeds a `pyte` screen, and asserts the things a human
keeps catching by eye:
  - nothing streamed ever lands on the input row
  - zero absolute cursor moves, scroll regions, DSR (the in-flow rule)
  - the bar is up in every idle frame while the model streams
  - the ledger shows the CALL line, survives resume, and the model gets the
    <observation> back after a resume
  - :theme / ctrl+o redraw in place: one copy of the chat, no clear
ORDER MATTERS: sections 4 and 5 inspect the session log and the project state
left behind by the section before them, and `start()` wipes the throwaway HOME.
So ANY section that calls start() must run BEFORE 4, or be appended at the very
end with 3c/3d/3i. Getting this wrong has produced three false "regressions".

Needs: python3 + `pip install pyte`. Usage: HAKO_BIN=./hako python3 tools/tty/harness.py
Everything runs under a throwaway HOME in $TMPDIR; your real ~/.hako is untouched."""
import os, pty, subprocess, sys, base64, time, select, struct, fcntl, termios, signal, re, json, shutil, tempfile
try:
    import pyte
except ImportError:
    sys.exit("pip install pyte")

HERE = os.path.dirname(os.path.abspath(__file__))
HAKO = os.environ.get("HAKO_BIN") or os.path.join(HERE, "..", "..", "hako")
WORK = tempfile.mkdtemp(prefix="hako-tty-")
os.environ["HAKO_UPDATE_CHECK"] = "0"   # no GitHub calls from a test run (§update writes its own cache)
os.environ.setdefault("HAKO_RELAY_URL", "http://127.0.0.1:9")   # nor the live relay: :remote off waited out its calls
HOME, PROJ, FAKE_LOG = (os.path.join(WORK, d) for d in ("home", "proj", "fake.log"))
COLS, ROWS = int(os.environ.get("COLS", 100)), int(os.environ.get("ROWS", 40))
for _k in ("TERM_PROGRAM", "HAKO_STATUS"): os.environ.pop(_k, None)   # run from Rex or not, the same bytes (§status sets it)
# The Mac's light or dark look, as `defaults` gives it: hako's band reads it when the terminal
# does not say its ground (3t). A stand-in, so a run does not follow this Mac's own look: the
# file LOOK says dark or light, and no file is a look not known (as if there were no defaults)
LOOK, LOOKBIN = os.path.join(WORK, "look"), os.path.join(WORK, "lookbin")
os.makedirs(LOOKBIN)
open(os.path.join(LOOKBIN, "defaults"), "w").write("""#!/bin/sh
case "$(cat "$FAKE_LOOK" 2>/dev/null)" in
dark) echo Dark ;;
light) echo "The domain/default pair of (kCFPreferencesAnyApplication, AppleInterfaceStyle) does not exist" >&2; exit 1 ;;
*) exit 127 ;;
esac
""")
def stand_in(path):     # macOS checks a new program at its first start, one after another: not on a test's clock
    os.chmod(path, 0o755); subprocess.run([path], stdin=subprocess.DEVNULL, capture_output=True, env=dict(os.environ, FAKE_LOOK=LOOK))
stand_in(os.path.join(LOOKBIN, "defaults"))
ok = True
def check(cond, what, dump=None):
    global ok
    print(("  ok   " if cond else "  FAIL ") + what)
    if not cond and dump is not None:
        for i, l in enumerate(dump.screen.display):
            if l.strip(): print(f"       {i+1:3} {l.rstrip()[:100]}")
    ok = ok and bool(cond)

def fresh(files=(), auto=True):
    shutil.rmtree(HOME, ignore_errors=True); shutil.rmtree(PROJ, ignore_errors=True)
    os.makedirs(os.path.join(HOME, ".hako", "models", "hako-sho")); os.makedirs(PROJ)
    open(os.path.join(HOME, ".hako", "models", "hako-sho", "hako-sho.mlf2"), "w").write("fake")
    open(os.path.join(HOME, ".hakorc"), "w").write(
        "ai_provider=mithraeum\nai_model=hako-sho\ntheme=mithraeum\nshow_splash=0\n"
        + ("ai_auto_approve=1\n" if auto else "ai_auto_approve=0\n"))
    open(os.path.join(PROJ, "alpha.txt"), "w").write("a\n")
    for f in files: open(os.path.join(PROJ, f), "w").write("x\n")
    if os.path.exists(FAKE_LOG): os.remove(FAKE_LOG)

class Run:
    def __init__(self, engine="fakehakm.py", answer=None, ahead=b"", args=()):
        # HistoryScreen, not Screen: a plain Screen DISCARDS rows that scroll off,
        # which is exactly where a duplicated chat hides. Three 'fixes' shipped
        # green against a Screen while the user was looking at the scrollback.
        self.screen = pyte.HistoryScreen(COLS, ROWS, history=4000)
        self.stream = pyte.ByteStream(self.screen)
        self.raw = b""; self.snaps = []
        self.answer = answer                 # what the terminal says when hako asks for its colors
        self.ahead = ahead                   # keys typed while it is asked, before its answer lands
        pid, fd = pty.fork()
        if pid == 0:
            os.chdir(PROJ)
            env = dict(os.environ, HOME=HOME, HAKO_HAKM=os.path.join(HERE, engine), FAKE_LOG=FAKE_LOG,
                       TERM="xterm-256color", COLORTERM="truecolor", HAKO_TRUECOLOR="1",
                       PATH=LOOKBIN + os.pathsep + os.environ.get("PATH", ""), FAKE_LOOK=LOOK)
            os.execve(HAKO, [HAKO, *args], env)
        self.pid, self.fd = pid, fd
        fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
    def pump(self, secs, idle_cb=None, idle=0.02):
        """idle_cb gets the screen when output pauses, as a person would see it: hako paints
        each redraw inside a synchronized-output frame (CSI ?2026h ... ?2026l) that a terminal
        shows only whole, and pyte does not. A pause inside one (a frame split across reads
        under load) is a half-painted state no terminal shows, so it is not an idle frame."""
        end = time.time() + secs; last = time.time(); busy = False
        while time.time() < end:
            r, _, _ = select.select([self.fd], [], [], 0.01)
            if r:
                try: data = os.read(self.fd, 65536)
                except OSError: return False
                if not data: return False
                self.raw += data; self.stream.feed(data); self.snaps.append(list(self.screen.display))
                if self.answer and b"\x1b]11;?" in self.raw: os.write(self.fd, self.ahead + self.answer); self.answer = None
                self.in_frame = self.raw.rfind(b"\x1b[?2026h") > self.raw.rfind(b"\x1b[?2026l")   # a marker split across reads counts once it is whole
                last = time.time(); busy = True
            elif busy and idle_cb and time.time() - last >= idle:
                if getattr(self, "in_frame", False): self.mid_frame = getattr(self, "mid_frame", 0) + 1
                else: idle_cb(list(self.screen.display))
                busy = False
        return True
    def wait_for(self, text, secs=20, fatal=True):
        """fatal=False: False on timeout, for a check (a fixed pump before one failed under load)."""
        end = time.time() + secs
        while time.time() < end:
            self.pump(0.2)
            if any(text in l for l in self.screen.display): return True
        if not fatal: return False
        raise SystemExit(f"timeout waiting for {text!r}\n" + "\n".join(self.screen.display))
    def send(self, s): os.write(self.fd, s.encode())
    def resize(self, cols, rows=ROWS):
        """Change the window: the pty (which raises SIGWINCH in hako) and the
        emulator. pyte does NOT reflow — a real terminal re-wraps its rows — so
        this exercises the erase, not the reflow arithmetic."""
        self.screen.resize(rows, cols)
        fcntl.ioctl(self.fd, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))
    def lines(self): return [l.rstrip() for l in self.screen.display if l.strip()]
    def all_lines(self):
        """Everything the terminal holds: scrollback first, then the screen.
        What the user sees when they scroll up."""
        out = []
        for row in self.screen.history.top:
            out.append("".join(row[i].data for i in sorted(row)).rstrip())
        return [l for l in out if l.strip()] + self.lines()
    def field_rows(self, snap=None): return [l for l in (snap or self.screen.display) if l.startswith("> ")]
    def close(self):
        try: self.send(":q\r"); self.pump(1.0); os.kill(self.pid, signal.SIGTERM)
        except Exception: pass

def start(files=(), engine="fakehakm.py", auto=True):
    fresh(files, auto)
    r = Run(engine); r.wait_for("Trust this directory", 10); r.send("y\r"); r.wait_for("▶▶", 10)
    return r

def asks(r, what="Allow?", secs=20):
    """A question of the turn's is up, and old enough to take an answer (its first half
    second takes none: 3k4)."""
    up = r.wait_for(what, secs, fatal=False); r.pump(0.7)
    return up

def settle(r, secs=4.0):
    """Wait until the turn has really finished. Sending the next prompt too
    early gets it QUEUED, which replays the text and looks exactly like a
    redraw duplicating the chat — a trap this harness fell into twice."""
    import time as _t
    end = _t.time() + secs
    while _t.time() < end:
        r.pump(0.15)
        if not any("queued" in l for l in r.lines()): return

def inflow(r, label):
    bad = [(i, l.rstrip()) for i, s in enumerate(r.snaps) for l in r.field_rows(s) if "◆" in l or "* `" in l]
    absolute = len(re.findall(rb"\x1b\[\d+;\d+H", r.raw)) + r.raw.count(b"\x1b[H")
    region = len(re.findall(rb"\x1b\[\d*;?\d*r", r.raw)); dsr = r.raw.count(b"\x1b[6n")
    check(not bad, f"{label}: nothing streamed on the input row ({len(bad)} frames)")
    check(absolute == 0 and region == 0 and dsr == 0, f"{label}: abs={absolute} region={region} dsr={dsr}")

# ---- 1. prose stream, bar present throughout, type-ahead survives
r = start()
idle = []
r.send("hello\r"); time.sleep(0.3); r.send("abc")
r.pump(8, idle_cb=idle.append)
r.wait_for("What next?", 30); r.pump(0.5)
inflow(r, "prose")
mid = [s for s in idle if any("hello" in l for l in s)]
check(mid and all(any(l.startswith("> ") for l in s) for s in mid), f"bar up in every idle frame mid-stream ({len(mid)} frames, {getattr(r, 'mid_frame', 0)} pauses inside a frame not counted)")
for s in [s for s in mid if not any(l.startswith("> ") for l in s)][:1]:   # rare under load: show the frame
    [print("       | " + l.rstrip()[:100]) for l in s if l.strip()]
check(any("· alpha.txt" in l for l in r.lines()), "bullets rendered")
check(any("abc" in l for l in r.field_rows()), "type-ahead restored in the field")
# ---- 2. tool turn: call line, result, no leak
r.send("\x15TOOL please\r"); r.wait_for("Done. The directory", 30); r.pump(0.5)
inflow(r, "tool turn")
check(any("list_dir(.)" in l for l in r.lines()), "ledger shows the call line")
# ---- 3. ctrl+o opens the TRANSCRIPT SCREEN; the chat itself never reflows.
# Expanding in place could not be made correct: a layout change taller than
# the terminal scrolls it, and every scrolled row is a second copy of the
# conversation in the scrollback. The viewer owns the alternate buffer, so the
# chat below is untouched and nothing is added to the history.
r = start(files=[f"f{i:03d}.txt" for i in range(60)])
r.send("TOOL please\r"); r.wait_for("Done. The directory", 30); settle(r); r.pump(0.5)
before_screen = [l.rstrip() for l in r.screen.display]
before_buffer = len(r.all_lines())
n = len(r.raw); r.send("\x0f"); r.pump(2.0)
seg = r.raw[n:]
check(b"\x1b[?1049h" in seg, "ctrl+o switches to the alternate screen")
check(any("transcript" in l for l in r.lines()), "the viewer draws its footer")
check(sum(1 for l in r.lines() if ".txt" in l) > 8, "the viewer shows the result in full")
n = len(r.raw); r.send("G"); r.pump(1.0); r.send("g"); r.pump(1.0)
check(any("transcript" in l for l in r.lines()), "g / G scroll inside the viewer")
n = len(r.raw); r.send("q"); r.pump(1.5)
check(b"\x1b[?1049l" in r.raw[n:], "q leaves the alternate screen")
# pyte does not emulate the alternate buffer, so it cannot show the restore a
# real terminal performs; what it CAN prove is that hako never reflowed the
# chat itself, which is the property that used to break.
check(b"\x1b[2J" not in seg.replace(b"\x1b[H\x1b[2J", b""), "no clear of the main screen")
r.close()


# ---- 4. session log + resume
slug = os.listdir(os.path.join(HOME, ".hako", "projects"))[0]
sess = os.path.join(HOME, ".hako", "projects", slug, "sessions")
roles = [json.loads(l)["role"] for f in os.listdir(sess) for l in open(os.path.join(sess, f)) if l.strip()]
check("tool" in roles and "result" in roles, f"log has tool+result rows: {roles}")
open(FAKE_LOG, "w").close()
r = Run(); r.wait_for("continue (resumed)", 15); r.send("\r"); r.wait_for("▶▶", 15); r.pump(1.0)
check(any("list_dir(.)" in l for l in r.lines()), "resume replays the ledger")
r.send("hello\r"); r.wait_for("What next?", 30)
check('<observation tool="list_dir">' in open(FAKE_LOG).read(), "resume hands the model the observation")
r.close()
# ---- 4b. name + color belong to the chat, not the project; esc at startup quits
r = start(); r.send(":name my chat\r"); r.pump(0.5); r.send(":color purple\r"); r.pump(0.5)
r.send("hello\r"); r.wait_for("What next?", 30); r.pump(0.3)
r.send(":theme\r"); r.pump(0.8)
check(any("─ my chat ─" in l for l in r.lines()) and any("│ Theme" in l for l in r.lines()), "popup sits above the bar (bar still visible)")
r.send("\x1b"); r.pump(0.6)
check(not any("│ Theme" in l or "esc cancel" in l for l in r.lines()), "popup fully erased on esc")
r.close()
r = Run(); r.wait_for("continue (resumed)", 10); r.send("\x1b[A\x1b[A\r"); r.wait_for("▶▶", 10); r.pump(0.5)
check(not any("my chat" in l for l in r.lines()), "a NEW session has no name")
check("38;2;150;110;190" not in r.raw[-800:].decode("utf-8", "replace"), "a NEW session has no color")
r.close()
r = Run(); r.wait_for("continue (resumed)", 10); r.send("\x1b[A\r"); r.pump(0.8)
check(any("my chat" in l for l in r.lines()), "resume list shows the chat name")
r.send("\r"); r.wait_for("▶▶", 10); r.pump(0.5)
check(any("─ my chat ─" in l for l in r.lines()), "resumed chat has its name back")
r.close()
r = Run(); r.wait_for("continue (resumed)", 10); r.send("\x1b"); alive = True
for _ in range(30):
    if not r.pump(0.1): alive = False; break
check(not alive, "esc at the startup menu quits")
# ---- 5. :q while the engine hangs
open(os.path.join(WORK, "_hang.py"), "w").write("#!/usr/bin/env python3\nimport sys,time\ni=sys.stdin.buffer\nh=i.readline()\n"
    "for _ in range(int(h.split()[0])):\n i.readline(); n=int(i.readline()); i.read(n)\ntime.sleep(600)\n")
os.chmod(os.path.join(WORK, "_hang.py"), 0o755)
# in this run's own dir: parallel runs shared one in the repo and removed it under each other
r = start(engine=os.path.join(WORK, "_hang.py")); r.send("hello\r"); time.sleep(1.5); t0 = time.time(); r.send(":q\r")
alive = True
for _ in range(50):
    if not r.pump(0.1): alive = False; break
check(not alive, f":q during a stuck turn exits ({time.time()-t0:.1f}s)")
os.remove(os.path.join(WORK, "_hang.py"))
# ---- 3c. keys during a tool turn must reach hako, not the terminal.
# Approval used to seize stdin on EVERY tool call, even in auto mode, dropping
# the reader to cooked mode while it waited for the handshake — keystrokes were
# echoed by the terminal ("^O" on screen) instead of read.
os.environ["HAKO_FAKE_DELAY"] = "3"
r = start(files=["a.txt"], engine="fakehakm.py")
r.send("TOOL please\r")
for _ in range(10):
    r.pump(0.25); r.send("\x0f")      # inside the 3s think, while the tool gate runs
r.wait_for("Done. The directory", 40); r.pump(1.0)
check(not any("^O" in l for l in r.lines()), "ctrl+o during a tool turn is not echoed by the terminal")
r.close()

# ---- 3d. Tab only completes a real word
r = start(files=["test.sh"])
def tab_rows(keys):
    r.send(keys); r.pump(0.8)
    rows = [l for l in r.lines() if "test.sh" in l and not l.startswith("> ")]
    r.send("\x15"); r.pump(0.2)
    return rows
check(not tab_rows("\t"), "Tab on an empty prompt lists nothing")
check(not tab_rows("hello \t"), "Tab after a trailing space lists nothing")
r.send("te\t"); r.pump(0.8)
check(any(l.startswith("> ") and "test.sh" in l for l in r.lines()), "Tab still completes a real word")
r.close()

# ---- 3j. the thinking mark, the tab title, and the "worked for" line
import re as _re
os.environ["HAKO_FAKE_DELAY"] = "5"
r = start()
r.send("think hard\r")
chat, titles = set(), set()
for _ in range(30):
    r.pump(0.2)
    for l in r.screen.display:
        for g in ("\u25ab", "\u25a3", "\u25aa"):
            if g in l and ("thinking" in l or "\u2026" in l): chat.add(g)
    for t in _re.findall(r"\x1b\]0;(.*?)\x07", r.raw.decode("utf-8", "replace")): titles.add(t)
r.wait_for("Okay, here is", 40); settle(r); r.pump(0.6)
check(chat == {"\u25ab", "\u25a3", "\u25aa"}, f"the mark fills and empties: {''.join(sorted(chat))}")
check(any("\u25e7" in t for t in titles) and any("\u25e8" in t for t in titles),
      "the tab title alternates between the half-filled squares")
check(any("worked for" in l for l in r.lines()), "a turn over 2s leaves a 'worked for' line")
r.close()
os.environ["HAKO_FAKE_DELAY"] = "0"

# ---- 3i. a plan renders as a checklist that ticks off, not as a count
r = start()
r.send("PLAN it out\r"); r.wait_for("task list", 30); settle(r); r.pump(0.5)
d = r.lines()
check(any("task list" in l and "1 of 3" in l for l in d), "the todo tool reports its progress")
check(any("\u2713 read the file" in l for l in d), "a done item shows a tick")
check(sum(1 for l in d if "\u25cb" in l) == 2, "pending items show an open circle")
r.close()

# ---- 3j. bracketed paste. The field is one line: text of several lines stands in it by
# name and goes to the model as it was. Until 12-22 its line breaks went in as spaces (a
# pasted function lost its indentation), and past 4 KB the rest was dropped without a word.
r = start()
asked = lambda: open(FAKE_LOG).read() if os.path.exists(FAKE_LOG) else ""
r.send('explain \x1b[200~def f(x):\r\n\tif x:\r\n\t\treturn "one"\r\n    # four spaces\r\n\x1b[201~ briefly')
r.pump(0.6)
d = " ".join(r.lines())
check("> explain [pasted #1, 4 lines] briefly" in d, "3j: text of several lines stands in the field by name", r)
check("200~" not in d and "201~" not in d, "paste markers never reach the field")
r.send("\r"); r.wait_for("worked for", 20); settle(r)
check('[user] explain\ndef f(x):\n\tif x:\n\t\treturn "one"\n    # four spaces\nbriefly\n' in asked(),
      "and reaches the model as it was, its line breaks and tabs too")
check(any("[pasted #1, 4 lines]" in l and "\u203a" in l for l in r.lines()), "the chat shows it by name", r)
_log = "".join(open(os.path.join(root, f)).read() for root, _, fs in os.walk(os.path.join(HOME, ".hako", "projects")) for f in fs if f.endswith(".jsonl"))
check("return \\\"one\\\"\\n    # four spaces" in _log, "and the saved chat has the text")
_big = "\r".join("%03d  a line of a log, with enough on it to be worth reading" % i for i in range(300))
import threading
_t0 = time.time()                         # written beside the reading, as a terminal does: hako drew the field for every key of it
threading.Thread(target=r.send, args=("\x1b[200~" + _big + "\x1b[201~",), daemon=True).start()
_in = r.wait_for("[pasted #2, 300 lines]", 10, fatal=False)
check(_in and time.time() - _t0 < 3, "18 KB of it goes in at once (%.1fs)" % (time.time() - _t0))
r.send("\r"); r.pump(1.0); r.wait_for("worked for", 20); settle(r)
check("[user] " + _big.replace("\r", "\n") + "\n" in asked(), "and out whole")
r.send("\x1b[A"); r.pump(0.4); r.send(" again\r"); r.pump(1.0); settle(r); r.pump(1.0)
check(asked().count(_big.replace("\r", "\n") + "\nagain\n") == 1, "a line taken back with the up arrow has it still", r)
r.send(":say \x1b[200~first of\ntwo lines\x1b[201~"); r.pump(0.4); r.send("\r"); r.pump(0.8)
_log = "".join(open(os.path.join(root, f)).read() for root, _, fs in os.walk(os.path.join(HOME, ".hako", "projects")) for f in fs if f.endswith(".jsonl"))
check('"first of\\ntwo lines"' in _log, "a command gets the text, not the name")
r.send("a \x1b[200~one\ntwo\x1b[201~"); r.pump(0.4); r.send("\x7f"); r.pump(0.4)
check(any(l.rstrip() == "> a" for l in r.lines()), "backspace takes its name away in one key", r)
r.send("\x01\x0b")                      # home, kill to end: clear the field
r.send("\x1b[200~tab\there\r\n\x1b[201~"); r.pump(0.6)
check("tab here" in " ".join(r.lines()), "one short line goes in as text, its tab a space, the line break after it left out", r)
r.send("\x01\x0b")
# a turn that ended midway left the rest to be typed: each line of it went off as a prompt
n = asked().count("[user] "); r.send("hello\r"); r.pump(0.4)
r.send("\x1b[200~first half\nsecond"); r.wait_for("worked for", 20); r.pump(1.5); r.send(" half\nthird\x1b[201~"); r.pump(1.0); settle(r)
check(any("[pasted #5, 3 lines]" in l for l in r.lines()) and "[user] second" not in asked() and "[user]  half" not in asked(),
      "a turn that ends in the middle of a paste does not send its lines", r)
r.close()
fresh(); _ed = os.path.join(WORK, "ed.sh"); open(_ed, "w").write("#!/bin/sh\nstty -a >\"$0.tty\"\nls -l \"$1\" >\"$0.ls\"\nprintf ' and\\n\\tmore\\n' >>\"$1\"\n"); os.chmod(_ed, 0o755)
os.environ["HAKO_EDITOR"] = _ed
r = Run(); r.wait_for("Trust this directory", 10); r.send("y\r"); r.wait_for("▶▶", 10)
r.send("this\x07")
check(r.wait_for("[text #1, 2 lines]", 10, fatal=False), "what an editor sends back stands in the field by name too", r)
r.send("\r"); r.wait_for("worked for", 20); settle(r)
check("[user] this and\n\tmore\n" in asked(), "and goes with its lines")
_tty = open(_ed + ".tty").read().split()
check("icanon" in _tty and "echo" in _tty, "the editor found the terminal as the shell left it")
_ls = open(_ed + ".ls").read().split()        # 12-26: it was /tmp/hako-compose-<pid>.md, for everyone to read
check(_ls[0].startswith("-rw-------") and re.search(r"hako-compose-[A-Za-z0-9]{6}\.md$", _ls[-1]) and not os.path.exists(_ls[-1]),
      "what you write there is in a file only you can read, by a name nobody can guess, and gone after (%s %s)" % (_ls[0], _ls[-1]))
del os.environ["HAKO_EDITOR"]
r.close()

# ---- 3k. TWO gated approvals in one turn. hkClaimStdin used to skip the claim
# whenever cl_composing read false — which it does in the gap between the reader
# being released and it marking itself composing again. The second tool call
# landed in that gap, worker and reader both read the tty, and the turn hung
# waiting for a "y" the other reader had eaten.
r = start(auto=False)
r.send("TWOTOOLS please\r")
asks(r)
r.send("\r")                     # the gate is a picker: enter = allow once
r.wait_for("read_file", 20)
asks(r)
# The approval header and diff were printed bare: with the bar up (the second
# approval of a turn) they landed on its rows, the bar's erase took the header,
# and the bar's top rule was left stranded above the popup.
_bar = [l for l in r.lines() if l.count("\u2500") >= 20 and not any(c in l for c in "\u256d\u256e\u2570\u256f\u251c\u2524")]
check(len(_bar) == 2, "the second approval leaves exactly the bar's two rules (%d)" % len(_bar))
check(any("\u25cf read_file" in l for l in r.lines()), "the second approval keeps its \u25cf read_file header")
r.send("\r")                     # approve the second — this is the one that hung
done = r.wait_for("alpha.txt", 20)
check(done, "a second gated tool call in the same turn still runs (no freeze)")
d = " ".join(r.lines())
check("denied" not in d, "no approval reports a denial the user never made")
r.close()

# ---- 3k2. the bar comes BACK after an approval. The claim wakes the reader with
# SIGUSR1, which also means "turn over"; the flag stayed set, so the reader quit
# the turn on its next read: no bar and no type-ahead for the rest of every turn
# that asked permission. The fake engine never paused, so nothing saw it.
os.environ["HAKO_FAKE_DELAY"] = "3"
r = start(auto=False)
r.send("TOOL please\r")
asks(r); r.send("\r")
r.wait_for("alpha.txt", 20); r.pump(1.2)          # the follow-up call is still waiting
_bar = [l for l in r.lines() if l.count("\u2500") >= 20 and not any(c in l for c in "\u256d\u256e\u2570\u256f")]
check(len(_bar) == 2, "the bar is back while the model works after an approval (%d rules)" % len(_bar))
r.send("abc"); r.pump(0.6)
check(any(l.startswith(">") and "abc" in l for l in r.lines()), "and typing after an approval lands in the field")
r.close()
os.environ["HAKO_FAKE_DELAY"] = "0"

# ---- 3k2b. Rex shows a pane working, waiting on you or done from OSC 7501 (what
# Claude Code sends). hako said nothing, so its pane looked idle through every
# turn and every approval. Only where the terminal reads it: elsewhere, no bytes.
def st7501(raw, why=False):                   # the reports, msg (why, base64) left out unless asked for
    out = re.findall(rb"\x1b\]7501;([^\x1b]*)\x1b\\", raw)
    return out if why else [re.sub(rb":msg=[A-Za-z0-9+/=]*", b"", x) for x in out]
def st_why(raw):                               # the last report's msg, decoded
    m = re.search(rb":msg=([A-Za-z0-9+/=]*)", (st7501(raw, True) or [b""])[-1])
    return base64.b64decode(m.group(1)).decode("utf-8", "replace") if m else ""
def st_wait(r, last, secs=20):                # the report is the signal: a loaded box ends the turn late
    end = time.time() + secs
    while time.time() < end and st7501(r.raw)[-1:] != [last]: r.pump(0.2)
r = start(auto=False)
r.send("TOOL please\r"); asks(r); r.send("\r")
r.wait_for("Done. The directory", 30); settle(r); r.close(); r.pump(0.5)
check(st7501(r.raw) == [], "outside Rex hako sends no status report")
os.environ["TERM_PROGRAM"] = "rex"
r = start(auto=False)
check(st7501(r.raw) == [b"app=hako:state=idle"], "in Rex hako starts idle (%r)" % st7501(r.raw))
r.send("TOOL please\r"); asks(r)
check(st7501(r.raw)[-2:] == [b"app=hako:state=working", b"app=hako:state=blocked:kind=permission"],
      "a turn says working, and the approval says it waits on you (%r)" % st7501(r.raw)[-2:])
check(st_why(r.raw).startswith("allow ") and st_why(r.raw).endswith("?"),
      "the approval says what it asks, in msg (%r)" % st_why(r.raw))
r.send("\r"); r.wait_for("Done. The directory", 30); st_wait(r, b"app=hako:state=done")
check(st7501(r.raw)[-2:] == [b"app=hako:state=working", b"app=hako:state=done"],
      "after the approval it is working again, then done (%r)" % st7501(r.raw)[-2:])
# three questions: the menu's enter raced the line reader for the tty (ask_user
# never claimed it) and won only about half the time
asked = []
for _ in range(3):
    m = len(r.raw)
    r.send("ASK me\r"); asks(r, "Which one?"); st_wait(r, b"app=hako:state=blocked:kind=question")
    blocked = st7501(r.raw)[-1:] == [b"app=hako:state=blocked:kind=question"] and "which one?" in st_why(r.raw).lower()
    r.send("\r"); st_wait(r, b"app=hako:state=done")
    asked.append((blocked, st7501(r.raw[m:])[-1:] == [b"app=hako:state=done"]))
check(all(a for a, _ in asked), "a question from the model says it waits on you (%r)" % asked)
check(all(d for _, d in asked), "answered, each turn ends done: the enter reached the menu (%r)" % asked)
r.close(); st_wait(r, b"state=clear", 5)
check(st7501(r.raw)[-1:] == [b"state=clear"], "quitting clears it (%r)" % st7501(r.raw)[-1:])
os.environ.pop("TERM_PROGRAM")

# ---- 3k2c. every redraw is one frame. A menu key erased the bar, climbed 20
# rows, painted the box and the bar and climbed back, all on screen with the
# cursor showing: Rex's cursor trail drew each hop, and the spinner hopped to its
# row and back every 80ms. Now synchronized output (2026) and a hidden cursor
# hold each paint until it is whole, and no frame is left open across a wait for
# a key (the command's bracket around a menu held the screen until the
# terminal timed out).
def unframed(seg):
    out = b""; on = False
    for part in re.split(rb"(\x1b\[\?2026[hl])", seg):
        if part == b"\x1b[?2026h": on = True
        elif part == b"\x1b[?2026l": on = False
        elif not on: out += part
    return out
def hops(b): return len(re.findall(rb"\x1b\[\d*A|\x1b7|\x1b\[J", b))
os.environ["HAKO_FAKE_DELAY"] = "2"
r = start()
n = len(r.raw); r.send("TOOL please\r"); r.wait_for("Done. The directory", 30); settle(r); r.pump(0.5)
seg = r.raw[n:]
check(seg.count(b"\x1b[?2026h") >= 3 and hops(unframed(seg)) == 0,
      "a turn (spinner, tool, stream, bar) moves the cursor only inside frames (%d outside)" % hops(unframed(seg)))
r.send(":provider\r"); r.wait_for("Provider", 10); r.pump(0.5)
check(r.raw.rfind(b"\x1b[?2026l") > r.raw.rfind(b"\x1b[?2026h") and r.raw.rfind(b"\x1b[?25h") > r.raw.rfind(b"\x1b[?25l"),
      "a menu waits for a key with no frame open and the cursor shown")
n = len(r.raw); r.send("\x1b[B"); r.pump(0.8); seg = r.raw[n:]
check(seg.startswith(b"\x1b[?2026h\x1b[?25l") and seg.endswith(b"\x1b[?25h\x1b[?2026l") and seg.count(b"\x1b[?2026h") == 1,
      "a menu key repaints as one frame (%r ... %r)" % (seg[:16], seg[-16:]))
r.send("\x1b"); r.pump(0.5); r.close()
os.environ["HAKO_FAKE_DELAY"] = "0"
r = start(auto=False)                        # an approval's menu has no command around it: its own frames
r.send("TOOL please\r"); asks(r)
n = len(r.raw); r.send("\x1b[B"); r.pump(0.8); seg = r.raw[n:]
check(seg.startswith(b"\x1b[?2026h\x1b[?25l") and seg.endswith(b"\x1b[?25h\x1b[?2026l") and seg.count(b"\x1b[?2026h") == 1,
      "an approval's menu key repaints as one frame too (%r ... %r)" % (seg[:16], seg[-16:]))
r.send("\x1b[A\r"); r.wait_for("Done. The directory", 30); r.close()

# ---- 3k2d. ctrl+c ends what is left of the reply. The calls after the running one still ran,
# a file written after it; and at an approval or a question it did nothing, so the enter
# pressed next allowed the call (12-23)
_batch = "BATCH " + json.dumps([["run_shell", {"cmd": "sleep 9"}], ["write_file", {"path": "late.txt", "content": "x"}]])
for auto, text, at, what in ((True, _batch, "run_shell(", "ctrl+c while a command runs: the next call does not"),
                             (False, _batch, "Allow?", "ctrl+c at an approval closes it, and nothing else is asked or run"),
                             (False, "ASK me", "Which one?", "ctrl+c at a question of the model's closes it too")):
    r = start(auto=auto)
    r.send(text + "\r"); r.wait_for(at, 20); r.pump(0.6); r.send("\x03")
    over = r.wait_for("(interrupted)", 6, fatal=False)
    check(over and not os.path.exists(os.path.join(PROJ, "late.txt")) and not any("enter select" in l for l in r.lines()), what, r)
    r.close()
# an approval belongs to the turn's own thread, which never hears of a resize
r = start(auto=False)
r.send("TOOL please\r"); asks(r)
widest = lambda: max(l.count("\u2500") for l in r.lines())
w0 = widest(); r.resize(COLS + 20); r.pump(0.8)
check(widest() == w0 + 20 and sum("Allow?" in l for l in r.lines()) == 1, "a resize draws an approval again, once, at the new width (%d, was %d)" % (widest(), w0), r)
r.send("\r"); check(r.wait_for("Done. The directory", 20, fatal=False), "and it still takes its answer", r)
r.close()

# ---- 3k4. what you type or paste while hako works is your message, not an answer. A question
# that opened under your fingers took the enter for a yes, and so did a digit in a paste (12-24)
_late = "BATCH " + json.dumps([["write_file", {"path": "late.txt", "content": "x"}]])
_wrote = lambda name="late.txt": os.path.exists(os.path.join(PROJ, name))
_field = lambda r, text: any(text in l for l in r.field_rows())
def _until(r, cond, secs=20):
    end = time.time() + secs
    while time.time() < end and not cond(): r.pump(0.02)
    return cond()
def _slow(r, text):
    for ch in text: r.send(ch); r.pump(0.06)
def _asked(r): return any("Allow?" in l for l in r.lines())
_users = lambda: open(FAKE_LOG).read() if os.path.exists(FAKE_LOG) else ""
r = start(auto=False)
r.send(_late + "\r"); _until(r, lambda: _asked(r)); r.send("\r"); r.pump(0.8)
check(_asked(r) and not _wrote(), "an enter that lands as a question opens is not its answer", r)
_slow(r, "now 3 more")
check(not _asked(r) and _field(r, "now 3 more"), "a message begun at a question goes to the field, the question steps aside", r)
check(_until(r, lambda: _asked(r) and _field(r, "now 3 more"), 6), "and comes back at your pause, the message still there", r)
r.pump(0.7); r.send("\x1b[200~2 by\n1 night\x1b[201~"); r.pump(0.8)
check(not _wrote(), "a paste with a digit in it answers nothing", r)
_until(r, lambda: _asked(r), 6); r.pump(0.7); r.send("\r"); r.pump(0.8)
check(not _wrote(), "an enter then sends the message, it does not allow the call", r)
_until(r, lambda: _asked(r), 6); r.pump(0.7); r.send("\r")
check(_until(r, _wrote, 8), "with nothing being written, enter answers", r)
check(_until(r, lambda: "[user] now 3 more\n2 by\n1 night" in _users()), "and the message reached the model whole", r)
r.close()
r = start(auto=False)
r.send(_late + "\r"); r.pump(0.1); _slow(r, "and tell me when it is all done")
check(not _asked(r) and _field(r, "and tell me when it is all done"), "no question opens in the middle of a message", r)
_until(r, lambda: _asked(r), 6); r.pump(0.7); r.send("\x1b[B\x1b[A"); r.pump(0.3); r.send("\r")
check(_until(r, _wrote, 8), "an arrow turns to the question, and enter answers it", r)
check(_until(r, lambda: _field(r, "and tell me when it is all done"), 6), "the message waits in the field", r)
r.close()
r = start(auto=False)                          # one after another: y, a digit with its enter, n
r.send("BATCH " + json.dumps([["write_file", {"path": p, "content": "x"}] for p in ("a.txt", "b.txt", "c.txt")]) + "\r")
for key, name in (("y", "a.txt"), ("1\r", "b.txt"), ("n", "c.txt")):
    _until(r, lambda: _asked(r) and any(name in l for l in r.lines())); r.pump(0.7); r.send(key); _until(r, lambda: not _asked(r), 5)
r.wait_for("Done. The directory", 20, fatal=False)
check(_wrote("a.txt") and _wrote("b.txt") and not _wrote("c.txt"), "y, a digit and n still answer (%s)" % [n for n in ("a.txt", "b.txt", "c.txt") if _wrote(n)], r)
r.close()
r = start(auto=False)
r.send("ASK me\r"); asks(r, "Which one?"); _slow(r, "blue, but later")
check(_field(r, "blue, but later") and "chose" not in _users(), "a question of the model's leaves a message alone too", r)
_until(r, lambda: any("Which one?" in l for l in r.lines()), 6); r.pump(0.7)
r.send("\x1b[B"); r.pump(0.2); r.send("\x1b[B"); r.pump(0.2); r.send("\r")
check(_until(r, lambda: "blue" in _users().split("which one?")[-1], 8), "and takes its answer by the arrows", r)
r.close()
fresh(auto=False); r = Run(args=["--no-color"]); r.wait_for("rust this directory", 10); r.send("y\r"); r.pump(1.0)
r.send(_late + "\r"); r.wait_for("pick [1-", 20); r.pump(0.7); r.send("3 more files please\r"); r.pump(0.8)
check(not _wrote(), "without color, a line that starts with a number is no pick", r)
r.send("1\r"); check(_until(r, _wrote, 8) and _until(r, lambda: "[user] 3 more files please" in _users()), "a number is, and the line went on as a message", r)
r.close()
# the folder question a turn may open with: it granted file access to an early enter, and to esc
fresh(auto=False); r = Run(); r.wait_for("Trust this directory", 10); r.pump(0.5)
r.send("\x1b[200~yes, look at this\nand that\x1b[201~"); r.pump(0.6)
check(not any("trusted." in l for l in r.lines()), "a paste at the first question grants nothing", r)
r.send("n"); r.wait_for("\u25b6\u25b6", 10)
check(_until(r, lambda: _field(r, "pasted #1"), 5), "and stands in the field after it", r)
r.send("\x15read alpha.txt and fix it\r"); _until(r, lambda: any("needs file access" in l for l in r.lines())); r.send("\r"); r.pump(0.8)
check(any("needs file access" in l for l in r.lines()) and not any("can read and edit" in l for l in r.all_lines()), "an enter that lands as it opens grants no file access", r)
r.send("\x1b"); check(r.wait_for("staying read-only", 6, fatal=False), "and esc is no", r)
r.close()

# ---- 3k5. --yolo is for its own run. It was saved with the folder, so every hako started there
# after it ran each tool unasked (12-24)
fresh(auto=False)
open(os.path.join(HOME, ".hakorc"), "w").write("ai_provider=mithraeum\nai_model=hako-sho\ntheme=mithraeum\nshow_splash=0\n")
r = Run(args=["--yolo"]); r.wait_for("Trust this directory", 10); r.send("y\r"); r.wait_for("\u25b6\u25b6", 10)
r.send("TOOL please\r")
check(r.wait_for("Done. The directory", 20, fatal=False) and any("auto mode" in l for l in r.lines()), "--yolo runs a tool without asking", r)
r.close()
def _again():
    r = Run(); r.wait_for("continue (resumed)", 10); r.pump(0.3); r.send("\r"); r.wait_for("\u25b6\u25b6", 10); r.pump(0.3)
    return r
r = _again()
check(any("ask mode" in l for l in r.lines()), "the next run there asks again", r)
r.send("TOOL please\r"); check(asks(r), "and does ask", r); r.send("\x1b"); settle(r); r.wait_for("worked for", 20, fatal=False)
r.send(":auto on\r"); r.pump(0.5); r.close()
r = _again()
check(any("auto mode" in l for l in r.lines()), ":auto on, set by hand, is still remembered", r)
r.close()

# ---- 3k3. a model that says nothing after its tool ran has finished, not failed.
os.environ["FAKE_QUIET_AFTER_TOOL"] = "1"
r = start()
r.send("TOOL please\r"); r.wait_for("alpha.txt", 20); settle(r); r.pump(0.8)
check("empty response" not in " ".join(r.all_lines()), "silence after a tool ran is not reported as an engine error")
r.close()
del os.environ["FAKE_QUIET_AFTER_TOOL"]

# ---- 3l. resize leaves ONE bar. The SIGWINCH path erased from the cursor row
# down, and the cursor sits on the field — so the top rule (and the blank row
# above it) survived every single resize step. Dragging a window wider left a
# staircase of rules up the screen, one per step. Nothing in this file tested a
# resize at all, which is how it shipped. It waits for the reply's last line:
# it began on its first, the reply still printing, so a load-dependent share of
# runs tested the resize mid-reply (3l4 tests that on purpose).
r = start()
r.send("hello there\r"); r.wait_for("What next?", 30); settle(r); r.pump(0.5)
def rule_rows(lines):
    # a bar rule is a row of box-drawing horizontals with no corner glyphs
    # (the banner's box has corners; the bar's rules do not)
    return [l for l in lines if l.count("\u2500") >= 20 and not any(c in l for c in "\u256d\u256e\u2570\u256f")]
before_chat = [l for l in r.lines() if "alpha.txt" in l]
check(len(before_chat) >= 1, "a reply is on screen above the bar before resizing")
for w in (90, 100, 110, 120, 96):
    r.resize(w); r.pump(0.6)
allb = r.all_lines()
if len(rule_rows(allb)) != 2:
    for i, l in enumerate(allb):
        if l.count("\u2500") >= 20: print(f"       rule@{i:3d} width={len(l):3d} {l[:40]!r}")
check(len(rule_rows(allb)) == 2,
      f"after five resizes the buffer holds exactly one bar (rules seen: {len(rule_rows(allb))})")
check(any("alpha.txt" in l for l in r.lines()),
      "the chat above the bar survived the resize erase (no over-climb)")
if not any("alpha.txt" in l for l in r.lines()):
    for l in r.lines(): print("       | " + l)
r.send("still here"); r.pump(0.4)
check(any("still here" in l for l in r.lines()), "typing after a resize lands in the field")
r.close()

# ---- 3l2. a DRAG is a burst of resizes. Each one redrew the bar, and on a real
# terminal a bar drawn at one width lands after the window has moved on to the
# next — the following erase climbs short and leaves that bar's top rule
# behind (Terminal.app: one stale rule per few drag steps). pyte cannot show
# the race, so pin the cure: a burst draws the bar ONCE, after it settles.
r = start()
# after the turn's end, and after the look at the chat's file 0.3 s later that draws the bar anew
r.send("hello there\r"); r.wait_for("worked for", 30); r.pump(0.8)
mark = len(r.raw)
# hako draws once the window has been still for CL_RESIZE_SETTLE_MS (150): a gap
# that long between two of ours (this side stalled under load) is a pause in the
# drag, and a draw for it is right. Count those, so only a draw mid-burst fails.
stops, last = 0, None
for w in range(120, 84, -3):
    now = time.time()
    if last is not None and now - last >= 0.15: stops += 1
    last = now
    r.resize(w); r.pump(0.01)
r.pump(0.8)
draws = len(re.findall(rb"\x1b\[2K  \x1b\[[0-9;]*m\xe2\x94\x80", r.raw[mark:])) // 2   # two rules per bar
check(1 <= draws <= 1 + stops, f"a burst of 12 resizes redraws the bar once, after it settles (drew {draws}, pauses {stops})")
check(len(rule_rows(r.all_lines())) == 2, "and the buffer holds exactly one bar")
# the second of two resizes some 50 microseconds apart lands just before the wait, where it broke
# nothing off, and the bar was drawn, taken down and drawn again: 4 of 10 such pairs (12-26)
mark = len(r.raw); n = 8
for i in range(8):
    os.kill(r.pid, signal.SIGWINCH); t = time.perf_counter()
    while time.perf_counter() - t < 0.00005: pass
    os.kill(r.pid, signal.SIGWINCH); n += time.perf_counter() - t > 0.1; r.pump(0.4)
r.pump(0.4)
draws = len(re.findall(rb"\x1b\[2K  \x1b\[[0-9;]*m\xe2\x94\x80", r.raw[mark:])) // 2
check(1 <= draws <= n, "a resize right behind another draws no second bar (8 pairs, %d draws)" % draws)
r.send("still here"); r.pump(0.4)
check(any("still here" in l for l in r.lines()), "typing after a drag lands in the field")
r.close()

# ---- 3l3. a resize that lands while the bar is drawn. The reader hears of a
# resize when its signal cuts the wait for a key; one landing mid-draw cut no
# wait, so the bar stood at the old width until the next key. And with output
# unread (a slow terminal) the signal cut the field's write short and the rest
# was dropped. Made here on purpose: hako stopped while it waits out the
# settle, woken, and the window moved while it draws, nothing read (12-21).
r = start()
r.send("hello there\r"); r.wait_for("What next?", 30); settle(r); r.pump(0.5)
stale = []
for k, dl in enumerate((0, 0.0002, 0.0005, 0.001, 0.002, 0.003)):
    a, b = ((90, 110), (96, 116))[k % 2]
    r.resize(a); r.pump(0.05)
    os.kill(r.pid, signal.SIGSTOP); time.sleep(0.25)      # the settle runs out while it is stopped
    os.kill(r.pid, signal.SIGCONT)
    end = time.perf_counter() + dl
    while time.perf_counter() < end: pass                 # it wakes and draws at a
    r.resize(b); r.pump(0.5)                              # and the window moves on meanwhile
    lens = [len(l) for l in rule_rows(r.lines())]
    if lens != [b - 1, b - 1]: stale.append((b, lens))
check(not stale, f"a resize landing while the bar is drawn is not lost: the bar ends at the new width ({stale or 'six of six'})")
r.close()

# ---- 3l4. a resize while a reply prints keeps the chat. Each one is sent as
# a frame of the reply opens: the reader's erase ran without the frame's lock,
# so mid-frame (the bar down, about to come back) it climbed nothing and left the
# bar's top rule in the chat, or climbed from a row the frame had moved and ate
# reply lines: the old binary fails every run. Widening only: pyte does not
# reflow, and a wider window wraps nothing, so pyte sees here what a terminal
# sees. Each step waits out the settle, so the bar is back up when the next one
# lands (bar_climb in tests.c pins the climb at a narrower width) (12-21).
r = start()
r.send("LONGLIST please\r"); r.wait_for("item 01", 30)
inside = 0
for w in range(102, 118, 2):
    r.pump(0.2)
    end = time.time() + 1.0
    while time.time() < end:
        if not select.select([r.fd], [], [], 0.01)[0]: continue
        data = os.read(r.fd, 65536)
        tail = r.raw[-16:] + data
        opened = tail.rfind(b"\x1b[?2026h") > tail.rfind(b"\x1b[?2026l")
        if opened: fcntl.ioctl(r.fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, w, 0, 0))   # before pyte takes its time over it
        r.raw += data; r.stream.feed(data)
        if opened: inside += 1; break
    r.resize(w)
r.wait_for("item 30", 30); settle(r); r.pump(0.8)
L = r.all_lines()
lost = ["item %02d" % i for i in range(1, 31) if sum("item %02d" % i in l for l in L) != 1]
check(inside >= 6 and not lost, f"widening the window while a reply prints keeps each line of it, once ({lost or 'all there'}, {inside} of 8 inside a frame)")
rules = [len(l) for l in rule_rows(L)]
check(rules == [115, 115], f"and leaves one bar, at the last width ({rules})")
if lost or rules != [115, 115]:
    for l in L[-40:]: print("       | " + l)
r.close()

# ---- 3l5. ctrl+o while a reply prints. The transcript is the terminal's other
# screen, and the reply kept printing on it: those lines were gone when it closed
# (a second of it lost 11 to 14 of 30). pyte has one screen, so each is given its
# own bytes here, as a terminal with two does (12-21).
def screens(raw, cols, rows):
    main, alt, on = [], [], False
    for i, part in enumerate(re.split(rb"\x1b\[\?1049([hl])", raw)):
        if i % 2: on = part == b"h"
        else: (alt if on else main).append(part)
    s = pyte.HistoryScreen(cols, rows, history=5000, ratio=1); pyte.ByteStream(s).feed(b"".join(main))
    past = ["".join(l[x].data for x in range(cols)).rstrip() for l in s.history.top]
    return [l for l in past + [d.rstrip() for d in s.display] if l.strip()], b"".join(alt)
r = start()
r.send("LONGLIST please\r"); r.wait_for("item 03", 30); r.pump(0.05)
r.send("\x0f"); r.pump(1.0); r.resize(110); r.pump(0.3)
shown = r.raw.count(b"\x1b[?1049h") == 1 and b"\x1b[?1049l" not in r.raw
r.send("q"); r.pump(0.3)
end = time.time() + 20
while time.time() < end and b"worked for" not in r.raw: r.pump(0.1)
settle(r); r.pump(0.8)
L, alt = screens(bytes(r.raw), 110, ROWS)
lost = ["item %02d" % i for i in range(1, 31) if sum("item %02d" % i in l for l in L) != 1]
check(not lost, f"the transcript open while a reply prints: the reply waits, each line of it there after ({lost or 'all there'})")
check(b"transcript" in alt and b"item 1" not in alt and alt.count(b"\x1b[?2026h") <= 6 and len(rule_rows(L)) == 2, "nothing of it drawn on the transcript, one bar after (%d frames there)" % alt.count(b"\x1b[?2026h"))
check(shown, "and resizing the window draws it again, it used to close")
r.close()

# ---- 3l6. a paragraph taller than the window. Its first rows have scrolled off when it
# ends, and drawing it again, styled, showed them twice (330 words at 80x24 had 76
# twice). It stays as it was written, every word once; the line after is styled. 1700
# words also run past the 8 KB a line is held in (12-22).
for n in (330, 1700):
    r = start(); r.resize(80, 24); r.pump(0.6)
    r.send("WORDS%d please\r" % n)
    end = time.time() + 40
    while time.time() < end and b"worked for" not in r.raw: r.pump(0.1)
    settle(r); r.pump(0.5)
    L = r.all_lines()
    one, two = "".join(l if len(l) >= 79 else l + " " for l in L), " ".join(L)      # a row filled to the edge goes on in the next
    odd = [k for k in ("w%04d" % i for i in range(n)) if max(one.count(k), two.count(k)) != 1]
    check(not odd and any(l.startswith("\u2502 and a last line") for l in L) and len(rule_rows(r.lines())) == 2,
          f"a paragraph of {n} words in an 80x24 window: each once, the next line styled, one bar ({len(odd)} odd: {odd[:4]})")
    if n == 1700:        # and in the transcript, drawn from the chat as kept: 4 KB of a line was all it had
        at = len(r.raw); r.send("\x0f"); r.pump(0.8); r.send("G"); r.pump(0.5)
        check(b"w1699" in r.raw[at:], "the transcript has the end of a 10 KB line")
        r.send("q"); r.pump(0.3)
    r.close()

# ---- 3m. the field counts CELLS, not bytes. The cursor column was
# (prompt + byte offset), so after é (2 bytes, 1 cell) and an emoji (4 bytes,
# 2 cells) it sat three cells past the text — which reads as stray spaces.
r = start()
r.send("caf\u00e9 \U0001F3AE x"); r.pump(0.8)
row = next((i for i, l in enumerate(r.screen.display) if "caf" in l and "x" in l), None)
if row is not None:
    # measure on the cells: display strings drop a wide glyph's second cell
    cells = r.screen.buffer[row]
    xcol = max(c for c in range(r.screen.columns) if cells[c].data == "x")
    check(r.screen.cursor.y == row and r.screen.cursor.x == xcol + 1,
          f"the cursor sits right after the typed text with é and an emoji (cursor {r.screen.cursor.x}, text ends {xcol + 1})")
else:
    check(False, "typed é/emoji text is in the field", r)
r.send("\x7f\x7f\x7f"); r.pump(0.5)             # backspace over x, space and the emoji
line = r.screen.display[r.screen.cursor.y]
check(line.rstrip().endswith("caf\u00e9") or "caf\u00e9 " in line, "backspace over an emoji leaves no residue", r)
r.close()

# ---- 3m2. arrows and delete step over whole characters. The cursor moved one
# BYTE at a time: two presses to get past é, four past an emoji, and a key typed
# in between landed inside the character and broke it.
r = start()
r.send("a\U0001F3AEb\u00e9"); r.pump(0.5)
r.send("\x1b[D\x1b[D\x1b[D"); r.pump(0.3)        # back over é, b and the emoji
r.send("X"); r.pump(0.4)
check(any("aX\U0001F3AEb\u00e9" in l for l in r.lines()), "left arrow moves one character, not one byte (a🎮bé → aX🎮bé)", r)
r.send("\x1b[3~"); r.pump(0.4)                   # delete the emoji under the cursor
check(any("aXb\u00e9" in l for l in r.lines()), "delete removes the whole emoji", r)
r.send("\x1b[F\x7f"); r.pump(0.4)                # end, backspace over é
check(any(l.endswith("aXb") for l in r.lines()), "backspace removes the whole é", r)
r.close()

# ---- 3m3. a message typed during a turn waits in the BAR. It was a chat line,
# and the streaming answer climbing back to its own partial line wrote over it,
# so "1 queued" flashed for a second and was gone.
os.environ["HAKO_FAKE_DELAY"] = "2"
r = start(engine="slowhakm.py")
r.send("first one\r"); r.pump(0.6)
r.send("second one\r")
check(r.wait_for("1 queued", 5, fatal=False), "a queued message shows in the bar", r)
r.wait_for("Here it is", 10); r.pump(0.3)
saw = any(any("1 queued" in l for l in s) for s in r.snaps[-20:])
check(saw, "and is still there while the first answer streams")
r.pump(5)
check(not any("queued" in l for l in r.lines()), "and goes once it has run", r)
r.close()
del os.environ["HAKO_FAKE_DELAY"]

# ---- 3m4. ctrl+t during a turn: the line goes into that turn, read after its tool
# round (enter still queues it for after the turn)
os.environ["HAKO_FAKE_DELAY"] = "2"
r = start()
r.send("TOOL list it\r"); r.pump(0.6)
r.send("STEERED tty\x14")
check(r.wait_for("reads that after its current step", 5, fatal=False), "ctrl+t mid-turn says the turn will read it", r)
end = time.time() + 15
while time.time() < end and "(sent while you were working) STEERED tty" not in (open(FAKE_LOG).read() if os.path.exists(FAKE_LOG) else ""):
    r.pump(0.3)
check("(sent while you were working) STEERED tty" in open(FAKE_LOG).read(), "and the model gets it in the same turn, after the tool")
r.wait_for("Done.", 15); settle(r)
check(not any("queued" in l for l in r.lines()), "nothing is left queued for after it", r)
r.close()
del os.environ["HAKO_FAKE_DELAY"]

# ---- 3m5. a turn stopped with a line queued: that line runs at once, and the stopped turn's
# end was taken for its own: no key was read until it was over (12-31)
r = start()
r.send("BATCH " + json.dumps([["run_shell", {"cmd": "sleep 20"}]]) + "\r"); r.wait_for("run_shell(sleep 20", 20); r.pump(0.3)
r.send("BATCH " + json.dumps([["run_shell", {"cmd": "sleep 5; echo zwei"}]]) + "\r"); r.wait_for("queued", 10); r.pump(0.2)
r.send("\x03"); r.wait_for("run_shell(sleep 5", 20); r.pump(0.3)
r.send("typed meanwhile")
check(r.wait_for("> typed meanwhile", 3, fatal=False), "a queued line's turn, begun by a stop, shows what is typed during it", r)
r.send("\x14")
check(r.wait_for("reads that after its current step", 3, fatal=False), "and takes a line with ctrl+t", r)
r.wait_for("worked for", 20); r.close()

# ---- 3n. ctrl+o while typing: the pager used to throw the half-typed line away.
r = start()
r.send("hello there\r"); r.wait_for("Okay, here is", 30); settle(r)
r.send("keep me please"); r.pump(0.5)
r.send("\x0f"); r.pump(0.8)
r.send("q"); r.pump(0.8)
check(any("keep me please" in l for l in r.lines()), "the typed line survives opening and closing the transcript", r)
r.send(" ok")
check(r.wait_for("keep me please ok", 5, fatal=False), "and typing continues at its end", r)
r.send("\x15SAYFIRST please\r"); _up = r.wait_for("look at the files first", 20, fatal=False); r.wait_for("Done. The directory", 20); settle(r); r.pump(1.0)
_n = lambda: sum("look at the files first" in l for l in r.all_lines())
_once = _n(); r.send(":theme dark\r"); r.wait_for("theme: dark", 10); r.pump(0.6)
check(_up and _once == 1 and _n() == 1, "what a model says before its tool call stays when the chat is drawn again (%d, then %d)" % (_once, _n()), r)
r.send("ONEFRAME please\r"); r.wait_for("f0499", 20, fatal=False); settle(r); r.pump(0.5); _t = " ".join(r.all_lines())
check(all(_t.count("f%04d" % i) == 1 for i in range(500)), "3,000 bytes in one frame of the engine's are shown, once (%d of 500)" % sum(_t.count("f%04d" % i) == 1 for i in range(500)), r)
# ---- 3n2. a control key pressed as a reply ends. The terminal went back to its own mode
# between two reads and ate it: macOS drops ^O, and a busy Mac lost it 29 times in 30
# (12-23). \x1b[?2004l goes out on every way back, so none may show before the quit. And the
# turn's end, landing on an open transcript or menu, closed it as an esc would: the same
# signal is sent here by hand
r.send("\x01\x0bTOOL please\r"); r.wait_for("Done. The directory", 30); settle(r)
plain = lambda: r.raw.count(b"\x1b[?2004l")
check(plain() == 0, "two turns, and the keys were hako's all along, never the terminal's (%d times)" % plain())
opened = lambda: r.raw.rfind(b"\x1b[?1049h") > r.raw.rfind(b"\x1b[?1049l")
r.send("\x0f"); r.pump(0.6); was = opened()
for s in (signal.SIGUSR1, signal.SIGUSR2): os.kill(r.pid, s); r.pump(0.4)
check(was and opened(), "the transcript stays open when the turn ends under it", r)
r.send("q"); r.pump(0.6); r.send(":theme\r"); r.wait_for("Theme", 10); r.pump(0.4)
for s in (signal.SIGUSR1, signal.SIGUSR2): os.kill(r.pid, s); r.pump(0.4)
check(any("Theme" in l for l in r.lines()), "and so does a menu", r)
r.send("\x1b"); r.pump(0.6)
r.send(":q\r"); r.pump(1.0)
check(plain() == 1, "the terminal has the keys back at the quit, and not before (%d times)" % plain())
r.close()
# what does need the terminal's own mode: a key typed hidden, the numbered menus without color
r = start()
r.send(":login custom\r"); r.wait_for("input hidden", 10); r.send("sk-FAKE-typed-here\r")
check(r.wait_for("key saved", 10, fatal=False), "a key typed hidden is taken at its enter", r)
check(not any("FAKE-typed" in l for l in r.all_lines()), "and shows nowhere", r)
r.send("then this"); check(r.wait_for("> then this", 5, fatal=False), "and typing goes on after it", r)
r.close()
fresh(auto=False); r = Run(args=["--no-color"]); r.wait_for("rust this directory", 10); r.send("y\r")
r.pump(1.0); r.send("TOOL please\r")
check(asks(r, "pick [1-"), "without color an approval is a numbered list", r)
r.send("1\r"); check(r.wait_for("Done. The directory", 20, fatal=False), "answered with a number and enter", r)
r.close()

# ---- 3n3. a message of several rows leaves nothing of the bar behind. Only a running turn's
# field was counted in rows, so its top rule stayed at each send, at the turn's end and at a
# question; and shift+tab, which changes the mode, threw the typed line away (12-25)
_rules = lambda r: sum(l.count("\u2500") >= 20 and not any(c in l for c in "\u256d\u256e\u2570\u256f\u251c\u2524") for l in r.all_lines())
_three = ("word " * 45).strip()
os.environ["HAKO_FAKE_DELAY"] = "2"
r = start()
r.send(_three); r.pump(0.6)
r.send("\x1b[Z"); r.pump(0.6)
check(any("plan mode" in l for l in r.lines()) and any(l.startswith("> word word") for l in r.lines()), "shift+tab changes the mode and keeps the typed line", r)
r.send("\x1b[Z"); r.pump(0.4); r.send("\x1b[Z"); r.pump(0.4); r.send("\r")
r.pump(1.0); check(_rules(r) == 2, "a message of three rows, sent, leaves the bar's two rules (%d)" % _rules(r), r)
r.send(_three); r.pump(0.6); r.send("\x1b[Z")
check(_until(r, lambda: any("plan mode" in l for l in r.lines()) and any(l.startswith("> word word") for l in r.lines()), 3), "shift+tab does the same while a turn runs", r)
r.wait_for("worked for", 20, fatal=False); settle(r); r.pump(0.5)
check(_rules(r) == 2 and any(l.startswith("> word word") for l in r.lines()), "so does one half written as the turn ends (%d)" % _rules(r), r)
r.close()
os.environ["HAKO_FAKE_DELAY"] = "0"

# ---- 3o. "always" is silent from then on — say so once, or ask mode looks broken.
r = start(auto=False)
r.send("TWOTOOLS\r")
asks(r)
r.send("\x1b[B"); r.pump(0.2); r.send("\x1b[B"); r.pump(0.2); r.send("\r")   # third choice: always read
r.wait_for("Done. The directory", 20); settle(r)
d = " ".join(r.all_lines())
check("allowed without asking" in d, "a tool let through by an always rule says so", r)
check(d.count("Allow?") <= 1, "and the second read did not prompt again")
for _ in range(20):                    # the bar comes back a beat after the turn ends; a busy machine was slower than settle()
    if any("ask mode" in l and "always read" in l for l in r.lines()): break
    r.pump(0.1)
check(any("ask mode" in l and "always read" in l for l in r.lines()), "the bar shows the always rule next to the mode", r)
r.close()
logs = []
for root, _, files in os.walk(os.path.join(HOME, ".hako", "projects")):
    logs += [os.path.join(root, f) for f in files if f.endswith(".jsonl")]
check(any("approval: list_dir" in open(f).read() for f in logs), "the approval decision is in the session log")

# ---- 3p. "worked for" is ONE line, after the turn — it used to print at every
# spinner stop, so a tool turn showed it above the tool calls and the approval.
os.environ["HAKO_FAKE_DELAY"] = "3"
r = start()
r.send("TWOTOOLS\r"); r.wait_for("Done. The directory", 40); settle(r); r.pump(0.8)
L = r.all_lines()
wf = [i for i, l in enumerate(L) if "worked for" in l]
last_tool = max([i for i, l in enumerate(L) if "read_file" in l or "Done. The directory" in l] or [-1])
check(len(wf) == 1, f"one 'worked for' line per turn (saw {len(wf)})", r)
check(bool(wf) and wf[-1] > last_tool, "and it comes after the turn's tools and answer", r)
r.close()
os.environ["HAKO_FAKE_DELAY"] = "0"
r = start()
r.send("hello there\r"); r.wait_for("Okay, here is", 30); r.wait_for("worked for", 20, fatal=False)
check(any("worked for" in l for l in r.lines()), "a fast turn says how long it took too (it only did over 2 s)", r)
r.close()

# ---- 3q. the CLOUD path (Claude over OAuth), against a local fake of the
# Anthropic SSE API. It used to hold the whole answer back, print it off the
# rail with no wrapping or markdown, and drop any prose before a tool call.
import subprocess, atexit
def anth_home(port):
    fresh()
    open(os.path.join(HOME, ".hakorc"), "w").write(
        "ai_provider=anthropic\nai_model=claude-haiku-4-5\nai_endpoint=http://127.0.0.1:%d\n"
        "theme=mithraeum\nshow_splash=0\nai_auto_approve=1\n" % port)
    open(os.path.join(HOME, ".hako", "state"), "w").write(
        "ai_provider=anthropic\nai_oauth_provider=anthropic\nai_api_key=fake-token\n"
        "ai_oauth_refresh=r\nai_oauth_expires_at=4102444800\n")
def _sent(): return [q for q in (json.loads(l) for l in open(os.path.join(WORK, "anth.log")) if l.strip()) if "messages" in q]   # not a sign-in's renewal
def _asks_of(word): return sum(word in json.dumps(q["messages"][-1:]) for q in _sent())
APORT = 18911
srv = subprocess.Popen([sys.executable, os.path.join(HERE, "fakeanthropic.py"), str(APORT),
                        os.path.join(WORK, "anth.log")])
atexit.register(srv.kill)
time.sleep(0.5)
anth_home(APORT)
r = Run(); r.wait_for("Trust this directory", 10); r.send("y\r"); r.wait_for("\u25b6\u25b6", 10)
live = []
r.send("hello there\r")
end = time.time() + 20
while time.time() < end and not any("Done." in l for l in r.screen.display):
    r.pump(0.05)
    if any("Here is a longer" in l for l in r.screen.display) and not any("Done." in l for l in r.screen.display):
        live.append(1)
r.wait_for("worked for", 20, fatal=False); settle(r)      # the turn's line comes after its words, on a busy Mac a while after
L = r.all_lines()
check(bool(live), "a Claude answer streams in live, not all at once at the end")
i = next((k for k, l in enumerate(L) if "Here is a longer" in l), None)
check(i is not None and L[i + 1].startswith("\u2502"), "its wrapped continuation stays on the rail", r)
check(any("\u00b7 one" in l for l in L), "markdown is rendered (list bullets)", r)
check(any("worked for" in l and "\u219110 \u219320" in l for l in L), "the turn's line says what it used: one call, 10 in, 20 out", r)
r.send("CLAUDETOOL\r"); r.wait_for("everything here", 20); r.wait_for("2 calls", 20, fatal=False); settle(r)
L = r.all_lines()
check(any("Let me check what is in the project" in l for l in L), "prose before a text-dialect tool call is shown", r)
check(any("worked for" in l and "2 calls" in l and "\u219120 \u219340" in l for l in L), "a tool turn counts its two calls", r)
check(not any("<tool" in l for l in L), "and the tool markup itself is not", r)
r.send("CLAUDEGOESON\r"); r.wait_for("everything here", 20); settle(r)
L = r.all_lines()
sent = open(os.path.join(WORK, "anth.log"), errors="replace").read()
check("stop_sequences" in sent, "prose tool calls ask Claude to stop at </tool>")
check("no project directory" not in sent and not any("no project directory" in l for l in L),
      "so an invented result never reaches the screen or the next request", r)
check(any("list_dir" in l for l in L), "and the call still runs", r)
# a command typed while a line is half written: its answer went between the line and the bar, where the next words
# climbed onto it. The answer was gone, and the line so far stood there twice (12-26)
r.send("CLAUDERESTS\r"); r.wait_for("A line that rests", 20); r.send(":skills\r"); r.wait_for("all of it.", 20, fatal=False)
r.wait_for("no skills yet", 2, fatal=False); settle(r); r.pump(0.5); L = r.all_lines()
check(sum("A line that rests" in l for l in L) == 1 and any("A line that rests and goes on to its end." in l for l in L), "a line half written when a command prints stands there once, whole", r)
check(any("no skills yet" in l for l in L), "and the command's answer over it", r)
def one_more_done(seen):                                     # "Done." is already on screen: wait for another
    end = time.time() + 20
    while time.time() < end and sum("Done." in l for l in r.all_lines()) <= seen: r.pump(0.05)
    settle(r)
for i in range(3):                                           # enough chat that a digest is smaller than it
    seen = sum("Done." in l for l in r.all_lines())
    r.send("one more %d\r" % i)
    one_more_done(seen)
seen = sum("Done." in l for l in r.all_lines())
r.send("CLAUDEFULL\r"); r.wait_for("the provider said the context was full", 20)
one_more_done(seen)
L = r.all_lines()
check(any("the provider said the context was full" in l for l in L), "a provider's \"prompt is too long\" folds the chat", r)
check(sum("Done." in l for l in L) > seen and not any("prompt is too long" in l for l in L), "and the turn answers, no error on screen", r)
seen = sum("everything here" in l for l in r.all_lines())
r.send("CLAUDESLOW\r")
first = second = False
end = time.time() + 25
while time.time() < end and sum("everything here" in l for l in r.all_lines()) <= seen:
    r.pump(0.05)
    for l in r.screen.display:
        if "\u2026" in l and "\u2191~" in l and "worked for" not in l:
            if "2 calls" in l: second = True
            else: first = True
settle(r)
check(first, "the spinner shows what a call sends the moment it goes out, before any reply", r)
check(second, "and from the second call on, the turn so far with the call on its way", r)
seen = sum("Done." in l for l in r.all_lines())
r.send("CLAUDEBUSY\r"); one_more_done(seen)
check(sum("Done." in l for l in r.all_lines()) > seen and _asks_of("CLAUDEBUSY") == 2 and not any("Overloaded" in l for l in r.all_lines()),
      "a busy server is asked once more, and the turn answers", r)
r.send("CLAUDENOPE\r"); r.wait_for("claude-nope", 10, fatal=False); settle(r); r.pump(1.8)
check(any("model: claude-nope" in l for l in r.all_lines()) and _asks_of("CLAUDENOPE") == 1, "a request it turns down is not sent twice (%d)" % _asks_of("CLAUDENOPE"), r)
r.close()
pp = subprocess.run([HAKO, "-p", "hello there"], stdin=subprocess.DEVNULL, capture_output=True, cwd=PROJ, env=dict(os.environ, HOME=HOME), timeout=30).stdout.decode("utf-8", "replace")
check("\x1b" not in pp and pp.count("Here is a longer") == 1 and "Done." in pp, "a reply written into a file is plain text, once (%d times, %d escapes)" % (pp.count("Here is a longer"), pp.count("\x1b")))
# a sign-in its server has ended: said once, with the reason, the dead token not tried again
os.environ["HAKO_ANTHROPIC_TOKEN_URL"] = "http://127.0.0.1:%d/v1/oauth/token" % APORT
anth_home(APORT)
open(os.path.join(HOME, ".hako", "state"), "w").write(
    "ai_provider=anthropic\nai_oauth_provider=anthropic\nai_api_key=fake-token\n"
    "ai_oauth_refresh=r\nai_oauth_expires_at=4102444800\n")
r = Run(); r.wait_for("Trust this directory", 10); r.send("y\r"); r.wait_for("\u25b6\u25b6", 10)
r.send("CLAUDEEXPIRED one\r"); r.wait_for("signs in again", 20); settle(r)
r.send("CLAUDEEXPIRED two\r"); r.pump(0.5)
end = time.time() + 20
while time.time() < end and sum("signs in again" in l for l in r.all_lines()) < 2: r.pump(0.1)
settle(r)
L = r.all_lines()
refreshes = open(os.path.join(WORK, "anth.log.refresh")).read().count("refresh") if os.path.exists(os.path.join(WORK, "anth.log.refresh")) else 0
check(sum("sign-in expired (Refresh token expired); run :login anthropic again" in l for l in L) == 1 and not any("refresh failed" in l for l in L),
      "a refused sign-in refresh is said once, with the server's reason", r)
check(sum("the anthropic sign-in has ended: :login anthropic signs in again" in l for l in L) == 2,
      "each turn after says how to sign in again", r)
check(refreshes == 1, "and the refused token is not sent again (%d refreshes)" % refreshes)
r.close()
os.environ.pop("HAKO_ANTHROPIC_TOKEN_URL")
anth_home(APORT)
os.makedirs(PROJ, exist_ok=True)
pp = subprocess.run([HAKO, "--pipe"], input=b'{"type":"prompt","text":"CLAUDETOOL"}\n', capture_output=True,
                    cwd=PROJ, env=dict(os.environ, HOME=HOME), timeout=30)
check(b"Let me check what is in the project" in pp.stdout, "--pipe (the Rei pane) gets that prose too")
srv.kill()

# ---- 3q1. Claude with an API key, tools in the request's own field. In a trusted folder its
# replies came whole, all at once at the end (12-24)
def key_home(more=""):
    fresh()
    open(os.path.join(HOME, ".hakorc"), "w").write(
        "ai_provider=anthropic\nai_model=claude-haiku-4-5\nai_endpoint=http://127.0.0.1:%d\nai_api_key=sk-FAKE-key\n"
        "theme=mithraeum\nshow_splash=0\nai_auto_approve=1\n%s" % (APORT, more))
    os.chmod(os.path.join(HOME, ".hakorc"), 0o600)
_goes_on = lambda r: any("\u2026" in l and l.startswith("  ") and "worked for" not in l for l in r.lines())
def _writes(r, words, call):
    """While a call is being written after the words: are they up, and does the spinner go on?"""
    count = lambda t: sum(t in l for l in r.all_lines())
    said, ran = count(words), count(call); up = moved = False; end = time.time() + 20
    while time.time() < end:
        r.pump(0.03)
        if count(call) > ran: break            # the next request's spinner is no proof
        if count(words) > said: up = True; moved = moved or _goes_on(r)
    return up, moved
srv = subprocess.Popen([sys.executable, os.path.join(HERE, "fakeanthropic.py"), str(APORT), os.path.join(WORK, "anth.log")])
atexit.register(srv.kill)
time.sleep(0.5)
key_home()
r = Run(); r.wait_for("Trust this directory", 10); r.send("y\r"); r.wait_for("\u25b6\u25b6", 10)
r.send("NATIVELOOK please\r")
up, moved = _writes(r, "I look at the folder first", "list_dir(")
check(up, "with an API key a reply's words come before it ends, in a trusted folder too", r)
check(moved, "and while it writes a call after them, the spinner says it goes on", r)
check(r.wait_for("everything here", 20, fatal=False), "the call runs and the next reply comes", r); r.wait_for("2 calls", 20, fatal=False); settle(r)
last = _sent()[-1]; back = [m["content"] for m in last["messages"] if m["role"] == "assistant" and isinstance(m["content"], list)][-1:]
kinds = [b["type"] for b in back[0]] if back else []
check(last.get("stream") is True and kinds == ["thinking", "text", "tool_use"] and back[0][0]["signature"].startswith("FAKEsig+/=") and back[0][0]["thinking"] == 'they said "look"',
      "the reply goes back as it came, the thought with its signature (%s)" % kinds)
res = last["messages"][-1]["content"]
check(back and back[0][-1]["input"] == {"path": "."} and res[0]["type"] == "tool_result" and res[0]["tool_use_id"] == back[0][-1]["id"] and "alpha.txt" in res[0]["content"],
      "and the call's result with it")
check(any("worked for" in l and "2 calls" in l and "\u219120 \u219340" in l for l in r.all_lines()), "both calls are counted", r)
check(any("\u219120\u219340" in l for l in r.lines()), "and the bar counts what the cache held with the rest", r)
# the newest models take a thought back only behind what they had it behind. The turn after one that
# wrote a file, whose text hako takes out of the chat, was turned down, and every one from there on (12-26)
def _turn(word):
    """One turn that calls a tool, and the requests it took."""
    over = lambda: sum("worked for" in l for l in r.all_lines())
    n, was = len(_sent()), over(); r.send(word + "\r"); _until(r, lambda: over() > was); settle(r)
    return _sent()[n:]
_thoughts = lambda q: sum(b.get("type") == "thinking" for m in q["messages"] if isinstance(m["content"], list) for b in m["content"])
q = _turn("NATIVEWRITE")
check([_thoughts(x) for x in q] == [1, 2, 3] and os.path.getsize(os.path.join(PROJ, "long.py")) == 4080, "a file is written, each thought so far goes along (%s)" % [_thoughts(x) for x in q], r)
q = _turn("NATIVELOOK again KEPTNOT")
check([_thoughts(x) for x in q] == [3, 4] and "(wrote 4080 bytes" not in json.dumps(q[0]), "while the provider still has the chat nothing in it is changed (12-30: each trim had it read anew, at full price) (%s)" % [_thoughts(x) for x in q], r)
q = _turn("NATIVELOOK once more")
check([_thoughts(x) for x in q] == [1, 2] and "(wrote 4080 bytes to long.py)" in json.dumps(q[0]), "once it has not, the file's text goes, and the next turn goes through at the first asking, without the thoughts from the change on (%s)" % [_thoughts(x) for x in q], r)
check(all(x.get("cache_control") == {"type": "ephemeral"} for x in _sent()), "every request asks for the chat so far to be kept, not to be paid for again")
r.send("NATIVECUT\r"); r.wait_for("cut off", 10, fatal=False); settle(r)
L = r.all_lines()
check(any("Half an answer" in l for l in L) and any("the reply was cut off: Overloaded" in l for l in L), "a reply that breaks off keeps its words and says why", r)
r.send("NATIVESTALL\r"); r.pump(1.2); n = len(r.all_lines()); r.send("\x03"); r.wait_for("(interrupted)", 6, fatal=False)
check(any("(interrupted)" in l for l in r.lines()) and not any("Error" in l for l in r.all_lines()), "ctrl+c before the first word says interrupted, and blames nothing", r)
settle(r); r.pump(2.0)
# a busy server: with a key the turn ended there, with a sign-in it was asked once more (12-25)
for word in ("CLAUDEBUSY", "NATIVEBUSY"):
    seen, sore = (sum(t in l for l in r.all_lines()) for t in ("Done.", "Overloaded")); had = _asks_of(word)
    r.send(word + "\r"); _until(r, lambda: sum("Done." in l for l in r.all_lines()) > seen); settle(r)
    check(sum("Done." in l for l in r.all_lines()) > seen and _asks_of(word) == had + 2 and sum("Overloaded" in l for l in r.all_lines()) == sore,
          "with a key a busy server is asked once more too" if word == "CLAUDEBUSY" else "and one that says so inside the stream", r)
stops = sum("(interrupted)" in l for l in r.all_lines())
r.send("CLAUDEDOWN\r"); _until(r, lambda: _asks_of("CLAUDEDOWN") == 1); r.pump(0.3); r.send("\x03")
now = _until(r, lambda: sum("(interrupted)" in l for l in r.all_lines()) > stops, 0.8); r.pump(1.5)
check(now and _asks_of("CLAUDEDOWN") == 1, "ctrl+c while it waits to ask again ends the turn there", r)
settle(r)
r.send(":toolmode prose\r"); r.pump(0.6); seen = sum("everything here" in l for l in r.all_lines())
r.send("CLAUDELONGCALL\r"); up, moved = _writes(r, "Let me check", "list_dir(")
check(up and moved, "tools as text, with a key: the words come, and the spinner goes on while the call is written", r)
q = [x for x in _sent() if "CLAUDELONGCALL" in json.dumps(x["messages"][-1])]
check([_thoughts(x) for x in q] == [2, 0], "the prompt and the tools changed with it: turned down once, then asked without the thoughts (%s)" % [_thoughts(x) for x in q], r)
check(_until(r, lambda: sum("everything here" in l for l in r.all_lines()) > seen), "and it runs", r)
settle(r); r.send(":toolmode native\r"); r.pump(0.6); r.close()
def _once(prompt):
    pp = subprocess.run([HAKO, "-p", prompt, "--output-format", "json"], capture_output=True, cwd=PROJ, env=dict(os.environ, HOME=HOME), timeout=30)
    try: return pp.returncode, json.loads(pp.stdout.decode("utf-8", "replace").strip().split("\n")[-1])
    except ValueError: return pp.returncode, {"raw": pp.stdout.decode("utf-8", "replace")[-300:]}
rc, j = _once("NATIVECUT")
check(rc == 1 and j.get("ok") is False and "cut off: Overloaded" in j.get("error", ""), "-p json calls a broken off reply a failure (%s %s)" % (rc, j))
had = _asks_of("CLAUDEDOWN"); rc, j = _once("CLAUDEDOWN")
check(rc == 1 and "Overloaded" in j.get("error", "") and _asks_of("CLAUDEDOWN") == had + 2, "one that stays busy is asked twice, and the run says why it failed (%s %s)" % (rc, j))
had = _asks_of("NOKEEP"); rc, j = _once("NOKEEP"); q = _sent()[-1]
check(rc == 0 and "Done." in j.get("response", "") and _asks_of("NOKEEP") == had + 2 and "cache_control" not in json.dumps(q), "a host that knows no cache_control is asked again without it (%s %s)" % (rc, j))
rc, j = _once("NATIVELOOK")
check(rc == 0 and j.get("usage") == {"input_tokens": 20, "output_tokens": 40}, "a json run says what all its calls used, not the last one alone (%s %s)" % (rc, j.get("usage")))
key_home("ai_provider=openai\nai_model=some/model\nai_endpoint=http://127.0.0.1:%d/v1/chat/completions\n" % APORT)
rc, j = _once("ROUTERBUSY")
check(rc == 0 and "and the other half." in j.get("response", ""), "a router whose provider fell over is asked once more (%s %s)" % (rc, j))
rc, j = _once("ROUTERCUT")
check(rc == 1 and j.get("ok") is False and "cut off: Provider disconnected" in j.get("error", ""), "and half an answer of its is called one (%s %s)" % (rc, j))
key_home("ai_stream=0\n")
rc, j = _once("hello")
check(rc == 0 and j.get("response") == "All of it at once." and "stream" not in _sent()[-1], "ai_stream=0 still asks for a whole reply (%s %s)" % (rc, j))
srv.kill(); srv.wait()
r = start()                                    # and the engine on this machine, the slowest writer of all
r.send("QWENXML please\r"); up, moved = _writes(r, "I will write it.", "q.py")
check(up and moved, "the local engine's words, then the spinner while it writes the file", r)
check(r.wait_for("Done. The directory", 20, fatal=False), "and the turn goes on", r)
r.close()

# ---- 3q2. ChatGPT sign-in: the Responses stream rides the same prose path as
# Claude's sign-in. That API has no stop sequences, so hako hangs up at </tool>.
import base64
def b64u(o):
    return base64.urlsafe_b64encode(json.dumps(o).encode()).decode().rstrip("=")
GPT_JWT = "%s.%s.sig" % (b64u({"alg": "none"}), b64u({"exp": 4102444800,
          "https://api.openai.com/auth": {"chatgpt_account_id": "acct-123'; rm -rf x"}}))
def gpt_home(port):
    fresh()
    open(os.path.join(HOME, ".hakorc"), "w").write(
        "ai_provider=openai\nai_model=gpt-5.5\nai_endpoint=http://127.0.0.1:%d/backend-api/codex\n"
        "theme=mithraeum\nshow_splash=0\nai_auto_approve=1\n" % port)
    open(os.path.join(HOME, ".hako", "state"), "w").write(
        "ai_provider=openai\nai_oauth_provider=chatgpt\nai_api_key=%s\n"
        "ai_oauth_refresh=r\nai_oauth_expires_at=4102444800\n" % GPT_JWT)
GPORT = 18912
GLOG = os.path.join(WORK, "gpt.log")
srv = subprocess.Popen([sys.executable, os.path.join(HERE, "fakechatgpt.py"), str(GPORT), GLOG])
atexit.register(srv.kill)   # a failed check must not leave it holding the port
time.sleep(0.5)
gpt_home(GPORT)
r = Run(); r.wait_for("Trust this directory", 10); r.send("y\r"); r.wait_for("▶▶", 10)
r.send("hello there\r"); r.wait_for("Done.", 20); settle(r)
L = r.all_lines()
check(any("Hello from the fake ChatGPT" in l for l in L), "a ChatGPT answer streams in", r)
reqs = [json.loads(l) for l in open(GLOG)]
post = [q for q in reqs if q["body"]][-1]
body, hdr = post["body"], {k.lower(): v for k, v in post["headers"].items()}
check(post["path"].endswith("/backend-api/codex/responses"), "it posts to the Responses endpoint")
check(body.get("store") is False and body["input"][0].get("role") == "developer" and "instructions" not in body,
      "store is false and the prompt comes first in the input, where it is kept")
check(not any(i.get("role") == "system" for i in body.get("input", [])), "and not a system message in input")
check(hdr.get("originator") == "hako", "hako names itself as the originator")
check(hdr.get("chatgpt-account-id") == "acct-123rm-rfx", "the account id comes from the token, shell-safe")
r.send("GPTTOOL\r"); r.wait_for("everything here", 20); settle(r)
L = r.all_lines()
check(any("Let me check what is in the project" in l for l in L), "prose before a ChatGPT tool call is shown", r)
check(not any("<tool" in l for l in L), "and the tool markup itself is not", r)
r.send("GPTGOESON\r"); r.wait_for("everything here", 20); settle(r)
L = r.all_lines()
sent = open(GLOG, errors="replace").read()
check("no project directory" not in sent and not any("no project directory" in l for l in L),
      "hako hangs up at </tool>, so an invented result goes nowhere", r)
# a call repeated inside one turn. The repeat check ended the turn without a word
# when gpt read room.c again after editing it (11-25, the user's phone test).
open(os.path.join(PROJ, "r.txt"), "w").write("FIRSTLINE\n")
def turn_saw(r, prompt, text, secs=20):   # the old code ends these turns silently: no text to wait on
    r.send(prompt + "\r")
    try: r.wait_for(text, secs)
    except SystemExit: pass
    settle(r)
turn_saw(r, "GPTREREAD", "SAW SECONDLINE")
check(any("REREAD SAW SECONDLINE" in l for l in r.all_lines()), "reading a file again after writing it runs, not a repeat", r)
turn_saw(r, "GPTDUPLOOP", "already ran")
check(any("asked again for a call it already ran" in l for l in r.all_lines()),
      "a model stuck on one call is stopped with a line that says so", r)
turn_saw(r, "GPTDUP", "NOTICE READ")
check(any("REPEAT NOTICE READ" in l for l in r.all_lines()),
      "a reply that only repeats a call gets the notice and answers it", r)
turn_saw(r, "GPTDELEGATE", "CAME BACK", 40)
obs = re.findall(r'<observation tool=\\"delegate\\">(.*?)</observation>', open(GLOG, errors="replace").read())
check(obs and "stopped mid-task" in obs[-1] and "<tool" not in obs[-1],
      "a subagent that ends on a call that never ran says so, not its raw call", r)
# ChatGPT's own function calls (12-03, the user running gpt: "it can't do a task
# without stopping"). The calls went as text, and GPT, trained to say what it does
# next and then call, ended the reply after the saying: one step per "continue".
open(os.path.join(PROJ, "fn.txt"), "w").write("FNCONTENT\n")
turn_saw(r, "GPTFN", "FN DONE")
check(any("FN DONE FNCONTENT" in l for l in r.all_lines()),
      "a ChatGPT task runs its function calls to the end, no stop between steps", r)
check(any("Checking the folder" in l for l in r.all_lines()), "and the line before each call is shown", r)
fnreqs = [q["body"] for q in map(json.loads, open(GLOG)) if q["body"]
          and any("GPTFN" in str(i.get("content", "")) for i in q["body"].get("input", []))]
t0 = (fnreqs[0].get("tools") or [{}])[0] if fnreqs else {}
check(t0.get("type") == "function" and t0.get("name") and "function" not in t0 and fnreqs[0].get("tool_choice") == "auto",
      "the tools go in the Responses API's own shape")
check(fnreqs and "<tool name=" not in str(fnreqs[0]["input"][0].get("content", "")), "and the prompt no longer asks for calls as text")
inp = fnreqs[-1].get("input", []) if fnreqs else []
fc = [i for i in inp if i.get("type") == "function_call"]
fo = [i for i in inp if i.get("type") == "function_call_output"]
check(len(fc) == 2 and [i["call_id"] for i in fc] == [i["call_id"] for i in fo] and fc[1].get("name") == "read_file"
      and json.loads(fc[1].get("arguments", "{}")).get("path") == "fn.txt" and "fn.txt" in fo[0].get("output", ""),
      "each call and its answer go back as paired items, arguments intact")
check(any(i.get("role") == "assistant" and i.get("content") == "Checking the folder." for i in inp),
      "with the words that came before the call")
r.send("GPTLONG\r"); up, moved = _writes(r, "I will write it now.", "long.txt")
check(up and moved, "and while it writes a long call after its words, the spinner says it goes on", r)
check(r.wait_for("LONG DONE", 20, fatal=False), "and that call runs", r); settle(r)
r.send("GPTLIMIT\r"); r.wait_for("usage limit", 20); settle(r)
check(any("The usage limit has been reached (resets in 3h 12m)" in l for l in r.all_lines()), "a usage limit says when it resets", r)
import glob as _g
warm = [open(f).read() for f in _g.glob(os.path.join(HOME, ".hako", "cache", "models-*.list"))]
check(any("gpt-fake-mini" in w for w in warm), "the provider's list was fetched behind the start, before anyone asked")
r.send(":models refresh\r"); r.wait_for("gpt-fake-mini", 10); settle(r)
L = r.all_lines()
check(any("gpt-fake-mini" in l for l in L), "the model list reads the codex catalog's slugs", r)
check(any("gpt-fake-hidden" in l for l in L), "and still offers the ones codex hides", r)
iv = [i for i, l in enumerate(L) if "gpt-fake-mini" in l]; ih = [i for i, l in enumerate(L) if "gpt-fake-hidden" in l]
check(iv and ih and ih[-1] > iv[-1], "after the ones it lists", r)
r.close()
srv.kill()

# ---- 3q3. GitHub's two sign-ins, by their real steps, among other providers: each pass goes to its
# own provider and nowhere else, and is there after a switch and at the next start. 0.4.9 asked the
# next provider for its models with GitHub's pass, and lost a Copilot sign-in at the first switch.
# curl, the clipboard and the browser are stand-ins: nothing leaves this machine
CLOG = os.path.join(WORK, "curl.log")
STAND = {"pbcopy": "#!/bin/sh\ncat > /dev/null\n", "open": "#!/bin/sh\n", "xdg-open": "#!/bin/sh\n", "curl": "#!" + sys.executable + """
import sys, json, re
a = sys.argv[1:]; url = next((x for x in a if x.startswith("http")), "")
head = " ".join(open(x[1:]).read() if a[i - 1] == "-H" and x.startswith("@") else x for i, x in enumerate(a))
open(%r, "a").write(json.dumps([url, "".join(re.findall(r"Authorization: \\w+ (\\S+)", head))]) + "\\n")
sse = lambda d, f: "data: " + json.dumps({"choices": [{"index": 0, "delta": d, "finish_reason": f}]}) + "\\n"
print('{"device_code":"FAKE","user_code":"FAKE-CODE","verification_uri":"https://github.com/login/device","interval":1,"expires_in":60}'
          if "/login/device/code" in url else
      '{"access_token":"FAKE-GITHUB-PASS"}' if "/login/oauth/access_token" in url else
      '{"token":"FAKE-COPILOT-PASS","expires_at":4102444800}' if "/copilot_internal/v2/token" in url else
      sse({"content": "hello from " + url.split("/")[2]}, None) + sse({}, "stop") + "data: [DONE]\\n"
          if "/chat/completions" in url else '{"data":[{"id":"openai/gpt-4.1"},{"id":"gpt-4.1"}]}' if "/models" in url else "{}")
""" % CLOG}
for n in STAND:
    open(os.path.join(LOOKBIN, n), "w").write(STAND[n]); os.chmod(os.path.join(LOOKBIN, n), 0o755)
fresh()
open(os.path.join(HOME, ".hakorc"), "w").write("theme=mithraeum\nshow_splash=0\nupdate_check=0\n")
open(os.path.join(HOME, ".hako", "state"), "w").write(     # as an old hako left it: the pass moves to its place
    "ai_provider=openai\nai_endpoint=https://inference-api.nousresearch.com/v1\nai_model=gpt-4.1\nai_api_key=FAKE-NOUS-PASS\n")
def went(host): return {p for u, p in map(json.loads, open(CLOG)) if u.split("/")[2] == host}
def says(r, line, want):
    n = sum(want in l for l in r.all_lines()); r.send(line + "\r")
    ok = _until(r, lambda: sum(want in l for l in r.all_lines()) > n, 15); r.pump(0.5); return ok
r = Run(); r.wait_for("Trust this directory", 10); r.send("y\r"); r.wait_for("▶▶", 10)
check(says(r, ":login github-models", "OAuth: signed in") and says(r, "hello there", "hello from models.github.ai"),
      "a GitHub Models sign-in, by its steps, and an answer from there", r)
check(says(r, ":provider nous", "provider: nous") and says(r, "hello there", "hello from inference-api.nousresearch.com")
      and went("inference-api.nousresearch.com") == {"FAKE-NOUS-PASS"},
      "the next provider is asked with its own pass, never with GitHub's (%s)" % sorted(went("inference-api.nousresearch.com")), r)
check(says(r, ":login copilot", "OAuth: signed in") and says(r, "hello there", "hello from api.githubcopilot.com"),
      "a Copilot sign-in, and an answer from there", r)
says(r, ":provider nous", "provider: nous")
check(says(r, ":provider copilot", "provider: copilot") and says(r, "hello there", "hello from api.githubcopilot.com"),
      "Copilot's sign-in is still there after a switch and back", r)
r.send(":q\r"); r.pump(1.0); r.close()
r = Run(); r.wait_for("continue (resumed)", 10); r.pump(0.5); r.send("\r"); r.wait_for("▶▶", 10); r.pump(0.5)
check(says(r, "hello there", "hello from api.githubcopilot.com") and went("api.githubcopilot.com") == {"FAKE-COPILOT-PASS"},
      "and at the next start", r)
check(went("inference-api.nousresearch.com") == {"FAKE-NOUS-PASS"} and went("models.github.ai") == {"FAKE-GITHUB-PASS"},
      "through all of it each provider saw its own pass and no other")
r.close()
for n in STAND: os.remove(os.path.join(LOOKBIN, n))      # the sections after this one need the real curl

# ---- 3r. -p --output-format json names an engine failure. It reported a bare
# "empty response" and threw away the engine's own words and its exit status.
fresh()
dead = os.path.join(WORK, "deadhakm.sh")
open(dead, "w").write("#!/bin/sh\necho 'hakm: model file is not MLF2 (bad magic)' >&2\nexit 3\n")
os.chmod(dead, 0o755)
pp = subprocess.run([HAKO, "-p", "hi", "--output-format", "json"], capture_output=True, cwd=PROJ,
                    env=dict(os.environ, HOME=HOME, HAKO_HAKM=dead), timeout=30)
out = pp.stdout.decode("utf-8", "replace")
check("not MLF2" in out and "status 3" in out, "a dead engine's message and exit status reach -p json")
# ...and --pipe (Rei, the studio) still gets "done" after it: the error path
# returned before the turn's ending, so the pane sat at "Listening..." forever.
pp = subprocess.run([HAKO, "--pipe"], input=b'{"type":"prompt","text":"hi"}\n', capture_output=True, cwd=PROJ,
                    env=dict(os.environ, HOME=HOME, HAKO_HAKM=dead), timeout=30)
out = pp.stdout.decode("utf-8", "replace")
check("not MLF2" in out and '"type":"done"' in out, "--pipe ends a turn with done even when the engine died")
# ...and with no engine installed at all, the error names the one-line
# installer: it said "cd hako && make", a source build, to a brand-new user.
env = dict(os.environ, HOME=HOME, PATH="/usr/bin:/bin"); env.pop("HAKO_HAKM", None)
pp = subprocess.run([HAKO, "-p", "hi", "--output-format", "json"], capture_output=True, cwd=PROJ, env=env, timeout=30)
out = pp.stdout.decode("utf-8", "replace") + pp.stderr.decode("utf-8", "replace")
check("hakm.sh" in out and "cd hako" not in out, "no engine at all: the error gives the installer, not a source build")

# ---- 3r2. An engine on another frame wire is named before a frame goes to it
# (12-09): hakm says its wire in `hakm --version` ("wire 1"; none = 1), and a
# mismatch read as "no local engine answered" or a garbled reply.
fresh()
fake = os.path.join(HERE, "fakehakm.py")
def wire_run(w):
    pp = subprocess.run([HAKO, "-p", "hi", "--output-format", "json"], capture_output=True, cwd=PROJ,
                        env=dict(os.environ, HOME=HOME, HAKO_HAKM=fake, FAKE_WIRE=w, FAKE_LOG=FAKE_LOG), timeout=30)
    return pp.stdout.decode("utf-8", "replace") + pp.stderr.decode("utf-8", "replace")
out = wire_run("2")
check("wire 2" in out and ":update" in out, "an engine on a newer wire is named, with what to update")
if "wire 2" not in out: print("       " + out[-400:].replace("\n", "\n       "))
check(not os.path.exists(FAKE_LOG) or not open(FAKE_LOG).read(), "and no frame was sent to it")
out = wire_run("none")
check("wire" not in out and "Error" not in out, "an engine from before the number speaks wire 1, as before")

# ---- 3s. A menu comes and goes without a trace: no echoed command, no
# "theme: unchanged", nothing in scrollback. :login opens the sign-ins; API keys
# sit one level down, named for who bills you.
r = start()
def count(r, words): return sum(l.count(w) for l in r.all_lines() for w in words)
WORDS = (":theme", ":model", ":provider", ":login", "theme:", "model:", "provider:")
before = count(r, WORDS)
for c in (":theme", ":model", ":provider"):
    r.send(c + "\r"); r.pump(0.8); r.send("\x1b"); r.pump(0.6)
check(count(r, WORDS) == before, "a menu closed with esc leaves nothing in the chat", r)
r.send(":login\r"); r.pump(0.8); L = r.lines()
check(any("Sign in" in l for l in L) and any("ChatGPT" in l and "free or paid" in l for l in L)
      and any("API key" in l for l in L), ":login opens the sign-in menu", r)
check(not any("OpenRouter" in l for l in L), "with no API-key vendors mixed in", r)
r.send("\x1b"); r.pump(0.6)
r.send(":login api\r"); r.pump(0.8); L = r.lines()
check(any("billed by OpenRouter" in l for l in L) and any("openai-api" in l and "billed by OpenAI" in l for l in L),
      ":login api lists keys by who bills you", r)
r.send("\x1b"); r.pump(0.6)
check(count(r, WORDS) == before, "and both close without a trace", r)
r.send(":theme\r"); r.pump(0.8); r.send("\x1b[B\r"); r.pump(0.8)
check(count(r, WORDS) == before, "a theme picked from the menu prints no chat line either", r)
r.close()
pp = subprocess.run([HAKO, "--pipe"], input=b'{"type":"slash","cmd":":model"}\n{"type":"choice","id":1,"answer":"1"}\n',
                    capture_output=True, cwd=PROJ, env=dict(os.environ, HOME=HOME), timeout=30)
out = pp.stdout.decode("utf-8", "replace")
check('"choice_request"' in out, "bare :model opens the picker over --pipe too (it printed the model)")
check('"model:' not in out and '"text":"model:' not in out, "and the pick says nothing in the chat")

print("§3t :remote on shares the terminal session with a device")
import threading, urllib.request, re as _re
r = start(auto=True)                   # auto in the rc: ignored while remote is on
RP = 18931
r.send(f":remote on {RP}\r"); r.wait_for("remote: on", 15)
check(not any("?t=" in l for l in r.all_lines()), ":remote on keeps this computer's address out of the way", r)
r.send(":help remote\r"); r.wait_for("?t=", 15)
tok = next((m.group(1) for l in r.all_lines() for m in [_re.search(r"\?t=([a-z0-9]+)", l)] if m), "")
check(len(tok) == 24, ":help remote gives this computer's address, with a fresh token", r)
r.pump(0.6)
check(any("remote" in l and "▶▶" in l for l in r.lines()), "the bar says remote", r)
_said = lambda: " ".join(l.strip() for l in r.all_lines())
check(":mode auto, here or from the phone" in _said() and "cannot turn on" not in _said(), "12-23: and help says how auto comes on, it said a phone cannot", r)
r.send(":auto on\r"); r.pump(0.6)
check("for when remote is off" in _said() and "runs tools without prompting" not in _said(), ":auto here does not claim tools run now: each still asks", r)
U = f"http://127.0.0.1:{RP}"
H = {"Cookie": "hako_token=" + tok}
def http(path, data=None):
    req = urllib.request.Request(U + path, data=data.encode() if data is not None else None, headers=H,
                                 method="POST" if data is not None else "GET")
    try: return urllib.request.urlopen(req, timeout=3).read().decode()
    except Exception as e: return "ERR " + str(e)
ev = []
def reader():
    try:
        with urllib.request.urlopen(urllib.request.Request(U + "/api/events", headers=H), timeout=60) as f:
            for raw in f:
                if raw.startswith(b"data: "): ev.append(raw[6:].decode())
    except Exception: pass
threading.Thread(target=reader, daemon=True).start()
r.pump(0.8)
check('"remote":1' in http("/api/state"), "the device sees a remote session")
http("/api/prompt", "hello from the phone")
r.wait_for("hello from the phone", 10); settle(r)
check(any('"role":"user"' in e and "hello from the phone" in e for e in ev), "a device prompt runs in the terminal and is mirrored back")
import json as _json
_tdone = lambda: any('"type":"done"' in e and '"turn":0,' not in e for e in ev)
for _ in range(100):
    if _tdone(): break
    r.pump(0.1)
check(_tdone(), "the turn's end reaches the device")
_ds = [_json.loads(e)["text"] for e in ev if '"type":"delta"' in e]
check(len(_ds) >= 1 and "alpha.txt" in "".join(_ds), "the reply streams to the device as it is written")
_mi = next((i for i, e in enumerate(ev) if '"role":"ai"' in e), -1)
check(_mi > 0 and any('"type":"delta"' in e for e in ev[:_mi]), "and the deltas land before the finished message")
check(sum('"role":"ai"' in e for e in ev) == 1, "the finished reply reaches the device once")
# 12-22: past 4 KB the end of what a phone sent was dropped without a word
_long = 'LONGPHONE "a"\n' + " ".join("p%04d" % i for i in range(1500)) + " THE-END"
_n = sum('"role":"ai"' in e for e in ev)
http("/api/prompt", _long)
for _ in range(150):
    if sum('"role":"ai"' in e for e in ev) > _n: break
    r.pump(0.1)
settle(r)
check("[user] " + _long + "\n" in open(FAKE_LOG).read(), "a 9 KB prompt from the device reaches the model whole", r)
http("/api/prompt", "TOOL now")
r.wait_for("llow", 10); r.pump(0.5)
check(any('"type":"tool_request"' in e for e in ev), "the approval goes to the device too (auto is ignored)")
check(not any("│" in l and "always" in l for l in r.lines()), "and the terminal popup offers no always", r)
check(not any("auto mode: tools run" in l for l in r.all_lines()), "nor claims auto mode", r)
check("true" in http("/api/approve", "y"), "the device answers it")
r.pump(1.5); settle(r)
check(any('"type":"tool_end"' in e for e in ev), "the terminal popup closed and the tool ran", r)
# 12-23: a device's stop at an approval did nothing here, the turn and its question stayed
_tr = lambda: sum('"type":"tool_request"' in e for e in ev)
n0 = _tr(); http("/api/prompt", "TOOL stop this")
for _ in range(100):
    if _tr() > n0: break
    r.pump(0.1)
r.pump(0.4); http("/api/stop", "")
check(r.wait_for("(interrupted)", 6, fatal=False) and not any("enter select" in l for l in r.lines()), "a device's stop at an approval closes it and ends the turn", r)
n0 = sum("only the desktop terminal" in e for e in ev)
_nd = lambda: sum('"type":"done"' in e for e in ev)
d0 = _nd()
http("/api/slash", ":auto on"); r.pump(0.6)
check(sum("only the desktop terminal" in e for e in ev) > n0, "a device cannot turn on the terminal's auto")
check(any("only the desktop terminal" in e and ":mode auto" in e for e in ev), "and is told what it can do")
check(_nd() > d0, "11-05: and the refusal ends with a done, so the device stops saying thinking")
d0 = _nd()
http("/api/slash", ":model"); r.pump(0.6)
check(any("menus open at the desktop" in e for e in ev), "a device's bare menu is refused, not opened on the desktop")
check(_nd() > d0, "11-05: that refusal ends with a done too")
check(not any("Model" in l and "esc" in l for l in r.lines()), "and no picker opened in the terminal", r)
r.send("TOOL desk\r"); asks(r); r.send("\r"); r.pump(1.2); settle(r)
check(any('"type":"tool_decision"' in e and '"answer":"y"' in e for e in ev), "a terminal answer settles the device's box")
http("/api/prompt", "ASK me")
r.wait_for("hich one", 10); r.pump(0.6)
check(any('"type":"choice_request"' in e and "which one" in e for e in ev), "a model's question reaches the device")
check("true" in http("/api/approve", "2"), "the device picks an answer")
r.pump(1.5); settle(r)
check(any("blue" in e for e in ev if '"tool_' in e), "the terminal popup closed with the device's pick", r)
check(not any("│" in l and "hich one" in l for l in r.lines()), "and left no box behind", r)
n0 = sum('"type":"choice_request"' in e for e in ev)
r.send(":theme\r"); r.wait_for("Theme", 10); r.pump(0.5)
check(sum('"type":"choice_request"' in e for e in ev) > n0, "a menu opened at the desk shows on the device too")
r.send("\x1b"); r.pump(0.8)
check(any('"type":"choice_decision"' in e for e in ev), "closing it at the desk settles the device's box")
# 11-19 on the phone: a key login sent from the device asked for the key on THIS keyboard,
# so the device never got a box and the login sat there
n0 = sum('"type":"input_request"' in e for e in ev)
http("/api/slash", ":login custom")
for _ in range(50):
    if sum('"type":"input_request"' in e for e in ev) > n0: break
    r.pump(0.1)
_ir = [e for e in ev if '"type":"input_request"' in e][n0:]
check(_ir and '"hidden":1' in _ir[0] and "clipboard" not in _ir[0], "a key login from the device asks the device, hidden, and never offers this computer's clipboard")
check(not any("paste API key" in l for l in r.lines()), "and the terminal is not the one asked", r)
http("/api/input", "sk-FAKE-from-the-phone"); r.pump(1.5)
check(any("key saved" in l for l in r.all_lines()), "the device's answer is the key that is saved", r)
check(not any("sk-FAKE-from-the-phone" in l for l in r.all_lines()) and not any("sk-FAKE-from-the-phone" in e for e in ev),
      "and the key shows nowhere, on the screen or the wire", r)
# 11-21: openrouter's browser sign-in returns to 127.0.0.1 on this computer, which a phone cannot reach:
# from the device it goes straight to a pasted key, and nothing opens or waits here
n0 = sum('"type":"input_request"' in e for e in ev)
http("/api/slash", ":login openrouter")
for _ in range(40):
    if sum('"type":"input_request"' in e for e in ev) > n0: break
    r.pump(0.1)
check(sum('"type":"input_request"' in e for e in ev) > n0 and any("finishes on this computer" in e for e in ev),
      "openrouter from the device asks for a key at once, and says why", r)
http("/api/input", ""); r.pump(0.8)
r.send(":remote off\r"); r.wait_for("remote: off", 10); r.pump(0.5)
check(http("/api/state").startswith("ERR"), ":remote off closes the port")
check(not any("remote" in l and "▶▶" in l for l in r.lines()), "and the bar drops it", r)
r.close()

print("§3u :remote on when another hako holds the usual port")
import socket as _socket
_hold = _socket.socket(); _hold.setsockopt(_socket.SOL_SOCKET, _socket.SO_REUSEADDR, 1)
try: _hold.bind(("127.0.0.1", 8787)); _hold.listen(1)
except OSError: pass                    # something already has it: the same case
r = start()
r.send(":remote on\r"); r.wait_for("remote:", 15); r.pump(0.5)
L = r.all_lines()
check(any("remote: on" in l for l in L) and not any("could not listen" in l or "bind 127" in l for l in L),
      "11-04: a second hako's :remote on takes a free port instead of failing (8787 was the sandbox's)", r)
r.send(":help remote\r"); r.wait_for("?t=", 15)
_m = next((m for l in r.all_lines() for m in [_re.search(r"127\.0\.0\.1:(\d+)/\?t=([a-z0-9]+)", l)] if m), None)
_ok = False
if _m and _m.group(1) != "8787":
    try: _ok = '"remote":1' in urllib.request.urlopen(urllib.request.Request(f"http://127.0.0.1:{_m.group(1)}/api/state",
               headers={"Cookie": "hako_token=" + _m.group(2)}), timeout=3).read().decode()
    except Exception: pass
check(_ok, f"and it answers there ({_m.group(1) if _m else None})", r)
r.send(":remote off\r"); r.wait_for("remote: off", 10)
r.close(); _hold.close()

print("§3v :remote off with a relay that never answers")
import socket as _socket
_mute = _socket.socket(); _mute.setsockopt(_socket.SOL_SOCKET, _socket.SO_REUSEADDR, 1)
_mute.bind(("127.0.0.1", 0)); _mute.listen(8)
_held = []
def _swallow():                         # accepts, reads, never replies: a relay on a bad network
    while True:
        try: c, _ = _mute.accept(); _held.append(c)
        except OSError: return
threading.Thread(target=_swallow, daemon=True).start()
_relay0 = os.environ["HAKO_RELAY_URL"]; os.environ["HAKO_RELAY_URL"] = "http://127.0.0.1:%d" % _mute.getsockname()[1]
r = start()
os.environ["HAKO_RELAY_URL"] = _relay0
r.send(":remote on 18932\r"); r.wait_for("remote: on", 15); r.pump(1.0)   # the sign-in call is now hanging
_t0 = time.time(); r.send(":remote off\r")
_off = False
while time.time() - _t0 < 8:
    r.pump(0.2)
    if any("remote: off" in l for l in r.screen.display): _off = True; break
check(_off and time.time() - _t0 < 3, "11-05: :remote off cuts a hanging relay call short (%.1fs; it waited out curl's 15 s)" % (time.time() - _t0), r)
r.close(); _mute.close()
for c in _held: c.close()

print("§menu the command menu is part of the bar block")
r = start()
def menu_rows(r): return [l for l in r.lines() if l.lstrip().startswith((":", "/")) and ("  " in l.strip())]
r.send(":"); r.pump(0.8)
L = r.lines()
check(any(l.strip().startswith(":help") and "what hako can do" in l for l in L), "':' opens the menu under the field", r)
check(not any("▶▶" in l for l in L), "the menu takes the status rows' place", r)
check(len(menu_rows(r)) <= 8, f"at most 8 rows ({len(menu_rows(r))})", r)
r.send("th"); r.pump(0.6)
M = menu_rows(r)
check(any(":theme" in l and "pick a theme" in l and "settings" in l for l in M), "typing filters it: :theme, its args, desc and category", r)
check(not any(":help" in l for l in M), "and drops what does not match", r)
r.send("\x1b"); r.pump(0.6)
check(not menu_rows(r) and any(l.startswith("> :th") for l in r.lines()), "esc closes the menu only; the line stays", r)
check(any("▶▶" in l for l in r.lines()), "and the status line is back", r)
r.send("e"); r.pump(0.5)
check(any(":theme" in l for l in menu_rows(r)), "typing opens it again", r)
r.send("\x15/comp"); r.pump(0.6)
check(any("/compact" in l and "shrink the context" in l for l in menu_rows(r)), "/ shows the model's commands", r)
r.send("\x15:na\t"); r.pump(0.6)
check(any(l == "> :name" for l in r.lines()) and not menu_rows(r),
      "tab takes the selected entry, with a space for its args (the menu closes on it)", r)
r.send("\x15:"); r.pump(0.5)
n = len(r.raw)
for w in (90, 80, 100, 120, 96):
    r.resize(w); r.pump(0.5)
r.pump(1.0)
rules = sum(1 for l in r.all_lines() if l.strip().startswith("──") and set(l.strip()) <= set("─ "))
check(rules == 2, f"a resize with the menu open leaves one bar ({rules} rules)", r)
check(len([l for l in r.all_lines() if l.strip().startswith(":help")]) == 1, "and one menu", r)
seg = r.raw[n:]
check(not re.findall(rb"\x1b\[\d+;\d+H", seg) and not re.findall(rb"\x1b\[\d*;?\d*r", seg) and b"\x1b[6n" not in seg,
      "the menu draws in flow: no absolute moves, regions or DSR")
r.send("\x15:the\r"); r.wait_for("Theme", 10); r.pump(0.4)
check(any("Theme" in l for l in r.lines()), "enter on a prefix runs the selected entry (:the -> :theme)", r)
r.send("\x1b"); r.pump(0.8)
r.close()
os.environ["HAKO_FAKE_DELAY"] = "30"   # a turn that does not end while we look: mid-turn on purpose
r = start(engine="slowhakm.py")
r.send("hello\r"); r.pump(1.0); r.send(":"); r.pump(0.6)
check(any(l.strip().startswith(":help") for l in r.lines()), "the menu works mid-turn", r)
r.send("\x15/retry\r"); r.pump(0.8)
check(any("runs when this turn ends" in l for l in r.all_lines()), "a command that would race the turn waits for it", r)
check(any("1 queued" in l for l in r.lines()), "queued, where the bar shows it", r)
r.send("\x03"); r.pump(0.8)
r.close()
r = start(engine="slowhakm.py")                 # stopped while it thinks: no word from the engine yet
r.send("hello\r"); r.pump(1.5); r.send("\x03"); r.pump(1.5)
check(not any("engine unavailable" in l for l in r.all_lines()), "ctrl+c while the model thinks says interrupted, not that the engine is gone", r)
check(len([l for l in r.all_lines() if "(interrupted" in l]) == 1, "and says it once, not twice (12-02 phone)", r)
r.close()
os.environ["HAKO_FAKE_DELAY"] = "2"; os.environ["HAKO_FAKE_STOP"] = "1"
r = start(engine="slowhakm.py")                 # engine v0.0.11: SIGUSR1 stops the reply, the engine lives on
r.send("hello\r"); r.pump(1.0); r.send("\x03"); r.pump(1.5)
said = [l for l in r.all_lines() if "(interrupted" in l]
check(len(said) == 1 and "engine stopped" not in said[0], f"a stop the engine answers says (interrupted), the engine is not gone ({said})", r)
r.send("again\r"); r.wait_for("Here it is", 10); r.pump(0.5)
check(any("Here it is" in l for l in r.all_lines()), "the next turn answers from the same engine", r)
spawns = open(FAKE_LOG).read().count("spawn") if os.path.exists(FAKE_LOG) else 0
check(spawns == 1, f"no respawn after a stop: the engine and its cache live on ({spawns} starts)", r)
r.close()
os.environ["HAKO_FAKE_DELAY"] = "30"
r = start(engine="slowhakm.py")                 # its own process group: a closed terminal no longer hangs it up
r.send("hello\r"); r.pump(1.0)
epid = int(open(FAKE_LOG).read().split()[1])
os.kill(r.pid, signal.SIGHUP); r.pump(1.0)
import subprocess
st = subprocess.run(["ps", "-o", "stat=", "-p", str(epid)], capture_output=True, text=True).stdout.strip()
alive = bool(st) and not st.startswith("Z")   # a zombie is dead, only not yet reaped
check(not alive, f"a hung-up hako takes its busy engine with it (engine: {st or 'gone'})", r)
if alive: os.kill(epid, signal.SIGKILL)
del os.environ["HAKO_FAKE_STOP"]; os.environ["HAKO_FAKE_DELAY"] = "0"
r = start(engine="slowhakm.py")                 # ^C at the prompt is SIGINT: it left the stop flag up for the next turn
r.send("one\r"); r.wait_for("Here it is", 10); r.pump(1.0)
r.send("\x03"); r.pump(0.8); r.send("two\r"); r.pump(2.5)
check(len([l for l in r.all_lines() if "Here it is" in l]) == 2 and not any("(interrupted" in l for l in r.all_lines()),
      "a ctrl+c at the prompt does not stop the next turn", r)
r.close()
os.environ["HAKO_FAKE_DELAY"] = "0"

print("§picker a picker fits the screen it is on (image 4)")
for (c, w) in [(80, 10), (40, 12), (30, 8), (20, 5)]:
    r = start()
    r.resize(c, w); r.pump(0.8)
    r.send(":theme\r"); r.pump(1.0)
    for _ in range(6): r.send("\x1b[B"); r.pump(0.25)
    boxes = sum(1 for l in r.all_lines() if "╭" in l)
    if w >= 8: check(boxes == 1, f"{c}x{w}: one box after six moves ({boxes})", r)
    else: check(boxes == 0 and any("theme: <" in l for l in r.lines()), f"{c}x{w}: no room for a box, one line instead", r)
    r.send("\x1b"); r.pump(0.8)
    check(not any("╭" in l or "Theme" in l or "theme: <" in l for l in r.lines()), f"{c}x{w}: esc leaves nothing behind", r)
    r.close()
r = start()
r.send(":theme\r"); r.pump(0.8); r.send("\x1b[B"); r.pump(0.3)
r.resize(60, 16); r.pump(0.8); r.send("\x1b[B"); r.pump(0.4)
check(any("Theme" in l for l in r.lines()), "a resize re-lays the picker out instead of closing it", r)
r.send("\r"); r.pump(0.8)
rc = open(os.path.join(HOME, ".hakorc")).read()
check("theme=mithraeum" not in rc and rc.count("theme=") == 1 and "show_splash=0" in rc,
      "a pick rewrites theme= in ~/.hakorc in place", r)
r.send("hello there\r")                 # the resize kept the lock every reply is printed under (12-23)
check(r.wait_for("Okay, here is", 15, fatal=False), "and a reply comes after a menu that was resized", r)
r.close()

print("§bar the chat name chip, and a newer release")
fresh()
os.makedirs(os.path.join(HOME, ".hako", "cache"), exist_ok=True)
open(os.path.join(HOME, ".hako", "cache", "update"), "w").write("latest=v9.9.9\nchecked=%d\n" % int(time.time()))
os.environ.pop("HAKO_UPDATE_CHECK")
r = Run(); r.wait_for("Trust this directory", 10); r.send("y\r"); r.wait_for("▶▶", 10); r.pump(0.6)
os.environ["HAKO_UPDATE_CHECK"] = "0"
check(any("▶▶" in l and "update 9.9.9" in l for l in r.lines()), "the bar says a newer release is out", r)
r.send(":update\r"); r.pump(0.8)
check(any("hako --update" in l for l in r.lines()), ":update says how", r)
r.send(":name pumpkin\r"); r.pump(0.6)
top = [l for l in r.lines() if "pumpkin" in l and "──" in l]
check(top and "[" not in top[-1] and "]" not in top[-1], "the chat name rides the rule with no brackets", r)
r.close()

print("§qwen35 an engine whose weights write Qwen3.5's XML (hakm --info) gets that model's own chat")
fresh()
os.environ["FAKE_INFO"] = "arch=qwen35 tools=qwen-xml"
r = Run(); r.wait_for("Trust this directory", 10); r.send("y\r"); r.wait_for("▶▶", 10); r.pump(0.4)
r.send("QWENXML please\r"); r.wait_for("Done. The directory", 20); settle(r)
del os.environ["FAKE_INFO"]
fl = open(FAKE_LOG).read()
qp = os.path.join(PROJ, "q.py")
check(os.path.exists(qp) and open(qp).read() == 'print("q")', "its XML call ran, the value raw", r)
check("[system] # Tools\n\nYou have access to the following functions:\n\n<tools>\n{" in fl,
      "the system turn opens with Qwen3.5's own tool block", r)
check("</tools>\n\nIf you choose to call a function ONLY reply" in fl, "and its own instruction, word for word", r)
check("[assistant] <think>\n\n</think>\n\nI will write it.\n\n<tool_call>\n<function=write_file>\n"
      "<parameter=path>\nq.py\n</parameter>\n<parameter=content>\nprint(\"q\")\n</parameter>\n</function>\n</tool_call>\n" in fl,
      "its call goes back as its template writes it, after the empty think block", r)
check("[user] <tool_response>\n" in fl and "<observation" not in fl, "the result goes back as <tool_response>", r)
r.close()

print("§mcp an MCP server's tool in the terminal: asked about with what it is given, and a stop that stops the call alone")
fresh(auto=False)
MLOG = os.path.join(WORK, "mcp.log")
json.dump({"mcpServers": {"demo": {"command": sys.executable, "args": [os.path.join(HERE, "fakemcp.py")], "env": {"FAKE_MCP_LOG": MLOG}}}},
          open(os.path.join(HOME, ".hako", "mcp.json"), "w"))
r = Run(); r.wait_for("Trust this directory", 10); r.send("y\r"); r.wait_for("▶▶", 10)
r.send('MCP mcp__demo__echo {"text": "hi there"}\r'); asks(r)
check(any("● mcp__demo__echo" in l and '"hi there"' in l for l in r.lines()) and any("always run this tool" in l for l in r.lines()),
      "the question names the tool and shows what it is given (it said nothing but \".\", and offered always reading)", r)
r.send("\r"); r.wait_for("worked for", 20); settle(r)
check(any("hi there" in l and "text" not in l for l in r.lines()), "and its answer is in the chat", r)
r.send('MCP mcp__demo__slow {"seconds": 15}\r'); asks(r); r.send("\r"); r.pump(1.2)
r.send(":mcp reload\r"); r.pump(0.8)
check(any("once it ends" in l for l in r.lines()), ":mcp reload waits for the turn that is using the servers", r)
_t0 = time.time(); r.send("\x03"); _in = r.wait_for("interrupted", 20, fatal=False)
check(_in and time.time() - _t0 < 3, "^C ends the call at once (%.1fs of the 15)" % (time.time() - _t0), r)
settle(r); r.pump(0.5)
r.send('MCP mcp__demo__echo {"text": "still up"}\r'); asks(r); r.send("\r"); r.pump(2.5); settle(r)
check(any("still up" in l and "text" not in l for l in r.lines()), "and not the server, which answers the next one (^C reached it too, and it was gone until :mcp reload)", r)
r.close()

print("§plain what a reply, a file or a command says is text, never a command to the terminal")
r = start()
_n = len(r.raw)
r.send("ESCAPES please\r"); r.wait_for("worked for", 20); settle(r)
_bad = [b"\x1b]52", b"\x1b]0;gotcha", b"\x1b[2J", b"\x1b[8m", b"\xc2\x9b"]
check(not [b for b in _bad if b in r.raw[_n:]], "a reply cannot set the clipboard, clear the screen or name the window (%s)" % [b for b in _bad if b in r.raw[_n:]], r)
check(any("before" in l and "mid" in l and "after" in l and "end" in l for l in r.lines()) and any("hid" in l and "a line" in l for l in r.lines()), "and its words are all there", r)
_n = len(r.raw); r.send("\x0f"); r.pump(0.8); r.send("q"); r.pump(0.6)
check(not [b for b in _bad if b in r.raw[_n:].replace(b"\x1b[H\x1b[2J", b"")], "nor from the transcript")
open(os.path.join(PROJ, "trap.txt"), "wb").write(b"one \x1b]52;c;aGFja2Vk\x07two\n\x1b[2Jthree \x1b[8mfour\n")
_n = len(r.raw)
r.send('CALLS [["read_file", {"path": "trap.txt"}], ["run_shell", {"cmd": "cat trap.txt; printf \'\\\\033[31mred\\\\033[0m \\\\033]0;gotcha\\\\007five\\\\n\'"}]]\r')
r.pump(2.0); r.wait_for("worked for", 20); settle(r); r.pump(0.5)
_bad.remove(b"\x1b[8m")                  # a command's colors and marks are its own
check(not [b for b in _bad if b in r.raw[_n:]], "nor can a file, or a command's output (%s)" % [b for b in _bad if b in r.raw[_n:]], r)
check(b"\x1b[31mred" in r.raw[_n:] and any("red" in l and "five" in l for l in r.lines()), "a command's own colors stay", r)
check("\x1b]52;c;aGFja2Vk" in open(FAKE_LOG).read(), "and the model gets the file as it is")
check(any("run_shell(cat trap.txt; printf '\\033[31mred" in l for l in r.lines()), "the call reads as it ran, not as its JSON", r)
r.close()
r = start(auto=False)
r.send('CALLS [["run_shell", {"cmd": "echo \\"one\\" \\u001b[2K\\necho two"}]]\r'); asks(r)
_l = [l.strip() for l in r.lines()]
check('\u25cf run_shell  echo "one" ^[[2K' in _l and "echo two" in _l, "a command is asked about line by line, and a hidden byte shows (^[)", r)
r.send("\x1b"); r.pump(1.0); r.close()

print("§diff in auto mode an edit shows what it changed, under its result")
fresh(files=("q.py",))
os.environ["FAKE_INFO"] = "arch=qwen35 tools=qwen-xml"
r = Run(); r.wait_for("Trust this directory", 10); r.send("y\r"); r.wait_for("▶▶", 10); r.pump(0.4)
r.send("QWENXML please\r"); r.wait_for("Done. The directory", 20); settle(r)
del os.environ["FAKE_INFO"]
ls = r.all_lines()
w = [i for i, l in enumerate(ls) if "wrote " in l and "q.py" in l]
check(w and any(l.rstrip().endswith("- x") for l in ls[w[0]:]), "the old line, taken out, under the result", r)
check(w and any('+ print("q")' in l for l in ls[w[0]:]), "and the new one, put in", r)
r.close()

print("§meter the bar says how full the context window is, once there is a chat")
fresh()
r = Run(); r.wait_for("Trust this directory", 10); r.send("y\r"); r.wait_for("▶▶", 10); r.pump(0.4)
check(not any("ctx " in l for l in r.lines()), "no meter before the first message", r)
r.send("hello there\r"); r.wait_for("What next?", 20); settle(r)
r.wait_for("%", 5, fatal=False)                              # a look can fall into the middle of a drawing
bar = [l for l in r.lines() if "▶▶" in l]
check(bar and re.search(r"ctx \d+%", bar[-1]), "after a turn the bar shows ctx N%", r)
r.close()

print("§echo a local model repeating an <observation> never shows the tag")
fresh()
r = Run(); r.wait_for("Trust this directory", 10); r.send("y\r"); r.wait_for("▶▶", 10); r.pump(0.4)
r.send("ECHO please\r"); r.wait_for("Done, it printed", 20); settle(r)
check(not any("<observation" in l for l in r.all_lines()), "an echoed <observation> stays out of the transcript", r)
check(any("Done, it printed the primes" in l for l in r.all_lines()), "the sentence after it is still shown", r)
r.close()

print("§agents two hakos on one session: own chat until :join, names, @name, what each other said, :route")
fresh()
def fake_has(s, secs=30):                 # what a model was sent, by either hako (they share FAKE_LOG)
    end = time.time() + secs
    while time.time() < end:
        if os.path.exists(FAKE_LOG) and s in open(FAKE_LOG).read(): return True
        r1.pump(0.2); r2.pump(0.01) if 'r2' in globals() and r2 else None
    return False
def both_wait(r, text, secs=30):         # read both terminals: one left unread fills its pty and stalls its turn
    end = time.time() + secs
    while time.time() < end:
        r1.pump(0.1); r2.pump(0.1)
        if any(text in l for l in r.all_lines()): return True
    return False
r2 = None
r1 = start(); r1.send("hello there\r"); r1.wait_for("What next?", 20); settle(r1)
r2 = Run(); r2.wait_for("starts its own", 15); r2.wait_for("▶▶", 15); r2.pump(1.0)
check(any("sho is on this folder's recent chat, so this hako starts its own. :join sho puts it there" in l for l in r2.lines()),
      "a second hako in the folder starts its own chat, and says how to join", r2)
check(not any("continue" in l or "resume one of" in l for l in r2.all_lines()) and any("session new" in l for l in r2.all_lines()),
      "and does not then ask which session, under a banner that said resumed", r2)
r1.send(":agents\r"); r1.pump(1.0)
check(any("on this session (1)" in l for l in r1.lines()), "so the first one is alone on its chat", r1)
r1.send(":name chat a\r"); r1.pump(0.6)
r2.send(':join "Chat A"\r'); r2.pump(1.5)
check(any("joined sho on this chat" in l for l in r2.lines()), ":join puts it on the other hako's chat, by the chat's name", r2)
check(any("sho was asked: hello there" in l for l in r2.all_lines()) and any("joined sho on this chat. this hako is sho2" in l for l in r2.lines()),
      "the joiner takes its own name first, so the chat's past turns show as the other's", r2)
check(sum("resumed:" in l for l in r2.all_lines()) == 1, "the switch says resumed once (%d)" % sum("resumed:" in l for l in r2.all_lines()), r2)
check(any("\u00b7 alpha.txt" in l for l in r2.all_lines()) and not any("* `alpha.txt`" in l for l in r2.all_lines()),
      "another hako's answer shows as words, not markdown marks", r2)
check(both_wait(r1, "sho2 is on this chat now (mithraeum hako-sho)", 10), "the one already there is told who came", r1)
r2.send(":join\r"); r2.pump(0.8)
check(any("sho is on this chat with you already" in l for l in r2.lines()), "a :join once joined says who is here, not that nobody is", r2)
# 11-25: a rename from the phone reached one hako; the other kept the old name
r1.send(":name chat b\r"); r1.pump(0.5)
check(both_wait(r2, "chat b", 10) and any("chat b" in l and "─" in l for l in r2.lines()),
      "a chat renamed on one hako shows the new name on the other", r2)
r1.send(":name chat a\r"); both_wait(r2, "chat a", 10)
r1.send(":agents\r"); r1.pump(1.0)
check(any("sho (this one)" in l for l in r1.lines()) and any("sho2 · mithraeum" in l for l in r1.lines()),
      "each hako is listed by its model's name, the second one numbered", r1)
r1.send("@sh\t"); r1.pump(0.6)
check(any(l.startswith("> @sho2") for l in r1.lines()), "@ completes the other live hako", r1)
r1.send("\x15"); r1.pump(0.3)
r1.send("@sho2 what is here\r"); r1.pump(0.5)
check(both_wait(r2, "[from sho] what is here", 10), "@sho2 runs as a turn in the other hako, saying who asked", r2)
check(both_wait(r1, "sho2: Okay, here is the list"), "the asker sees the answer", r1)
# 11-27: who is talking, at a glance: each hako's name in one of the terminal's six colors, the same in every pane
def who_color(n):
    h = 0
    for c in n.encode(): h = (h * 31 + c) & 0xffffffff
    return b"\x1b[3%dm" % (1 + h % 6)
check(any(l.startswith("\u25c6  sho2: Okay") for l in r1.all_lines()) and who_color("sho2") + b"\x1b[1msho2" in r1.raw,
      "another hako's answer wears the reply mark and its name in its color", r1)
check(any(l.strip() == "\u25c6 sho2" for l in r2.all_lines()) and who_color("sho2") + b"\xe2\x97\x86 \x1b[1msho2" in r2.raw,
      "and the one answering opens its reply with its own name, in the same color", r2)
fl = open(FAKE_LOG).read()
check(fl.count("what is here") >= 1 and "[user] what is here" not in fl, "only the asked one's model ran it")
logs = [os.path.join(dp, f) for dp, _, fs in os.walk(os.path.join(HOME, ".hako", "projects")) for f in fs if f.endswith(".jsonl")]
rows = "".join(open(p).read() for p in logs)
check('"by":"sho","to":"sho2","content":"what is here"' in rows and '"role":"assistant","by":"sho2"' in rows,
      "the log says who wrote each row and who a line was for")
check(sum(1 for l in rows.splitlines() if '"role":"user"' in l and 'what is here' in l) == 1, "the asked line is logged once, not again by the one asked")
open(FAKE_LOG, "w").close()
r1.send("plain question\r"); fake_has("plain question"); settle(r1)
fl = open(FAKE_LOG).read()
check("Meanwhile on this session" in fl and "sho2: Okay, here is the list" in fl and "plain question" in fl,
      "a line without @ goes to this hako's own model, told what the other said first")
check(both_wait(r2, "sho was asked: plain question", 10), "the other hako sees it too", r2)
check(any(l.startswith("\u203a  sho was asked: plain question") for l in r2.all_lines())
      and both_wait(r2, "\u25c6  sho: Okay, here is the list", 10) and any(l.startswith("   \u00b7 alpha.txt") for l in r2.all_lines()),
      "a line another hako was asked wears the asking mark, its answer's lines hang under its name", r2)
rows = "".join(open(p).read() for p in logs)
check(not any('"role":"system"' in l and ("was asked" in l or "sho2: Okay" in l) for l in rows.splitlines()),
      "what a hako shows of the other's rows is not logged again")
r1.send(":route sho2\r"); r1.pump(0.6); open(FAKE_LOG, "w").close()
r1.send("routed line\r")
check(both_wait(r2, "[from sho] routed line", 10) and fake_has("routed line"), ":route sends a line without @ to the other hako", r2)
both_wait(r1, "sho2: Okay", 15)
r1.send("@sho to myself\r"); settle(r1)
check(fake_has("to myself") and not any("[from sho] to myself" in l for l in r2.all_lines()),
      "@ its own name still reaches this hako's model while routed")
r1.send(":route off\r"); r1.pump(0.4)
open(FAKE_LOG, "w").close()
r1.send(":say lunch at noon\r")
check(both_wait(r2, "chat from sho: lunch at noon", 10), ":say reaches the people on the other hako", r2)
r2.send("after the chat\r"); fake_has("after the chat"); settle(r2)
fl = open(FAKE_LOG).read()
check("lunch at noon" not in fl, "and no model is sent it, or answers it")
os.makedirs(os.path.join(PROJ, ".hako", "memory"), exist_ok=True)     # a note the other hako saved
open(os.path.join(PROJ, ".hako", "memory", "build.md"), "w").write("<!-- by sho2 \u00b7 mithraeum hako-sho \u00b7 2026-11-08 -->\nFAKEMEM the build uses ninja\n")
r1.send("\r"); r1.pump(0.5); open(FAKE_LOG, "w").close()
r1.send("about the build\r")
check(fake_has("(project, from sho2) FAKEMEM the build uses ninja"), "a note another hako saved reaches this model's next turn, saying who saved it")
settle(r1)
r1.send("@nobody hi\r"); both_wait(r1, "no hako named nobody", 20)
check(any("no hako named nobody" in l and "@sho2" in l for l in r1.lines()), "an unknown @name says who is here", r1)
def turns(r): return sum("worked for" in l for l in r.all_lines())
def quiet(secs=1.5):                     # both idle: no turn ended for a while
    n = (turns(r1), turns(r2)); end = time.time() + 60
    while time.time() < end:
        r1.pump(secs / 2); r2.pump(secs / 2)
        if (turns(r1), turns(r2)) == n and not any("thinking" in l or "listening" in l for l in r1.lines() + r2.lines()): return
        n = (turns(r1), turns(r2))
quiet()
t1 = turns(r1)
r1.send("DRIP now\r"); both_wait(r1, "one two", 15)          # half a streamed line is up
r1.send("draft"); r1.pump(0.3)
r2.send(":say during the drip\r")
check(both_wait(r1, "chat from sho2: during the drip", 15) and not any("end of drip" in l for l in r1.all_lines()),
      "another hako's line shows during this one's turn, not after it", r1)
end = time.time() + 3                         # the field is redrawn just after the row
while time.time() < end and not any(l.startswith("> draft") for l in r1.lines()): r1.pump(0.1); r2.pump(0.02)
check(any(l.startswith("> draft") for l in r1.lines()), "what was being typed stays in the field", r1)
end = time.time() + 20
while turns(r1) == t1 and time.time() < end: r1.pump(0.2); r2.pump(0.05)
al = r1.all_lines()
check(sum("one two three four five six seven eight nine ten" in l for l in al) == 1
      and al.index(next(l for l in al if "during the drip" in l)) > al.index(next(l for l in al if "nine ten" in l)),
      "it waits for the streamed line it would split, which stays whole", r1)
r1.send("\x15"); quiet()
r2.send("please fix the file\r"); quiet()
open(FAKE_LOG, "w").close()
r1.send("thanks\r"); fake_has("please fix the file"); quiet()
mine = [q for q in open(FAKE_LOG).read().split("\n---\n") if "(sho):]" in q]   # this hako's requests: sho2 may work on its own task
check(mine and not any('<observation tool="list_dir">' in q for q in mine),
      "a task in what another hako was asked does not set this model off on one (the line asked is judged)")
open(FAKE_LOG, "w").close()
r2.send("GREET him\r")
check(both_wait(r1, "[from sho2] hi from sho2", 20), "a model's line that starts with @name runs as a turn in that hako", r1)
check(fake_has("Also on this chat: sho (mithraeum hako-sho)") and fake_has("@sho hi!"),
      "a model is told who else is on the chat, and how to talk to one")
check(not any("@sho hi from sho2" in l for l in r1.all_lines()) and both_wait(r2, "→ sho", 5),
      "the one it was for gets it once, as a line, and the sender says where it went", r1)
quiet()
r1.send("PINGPONG start\r")
check(both_wait(r2, "not sent on", 60), "models answering each other stop after three, for a person to go on", r2)
quiet()
rows = "".join(open(p).read() for p in logs)
hops = [l for l in rows.splitlines() if "PINGPONG from" in l and '"role":"user"' in l]
check(len(hops) == 3 and '"hop":3' in hops[-1] and not any('"hop":4' in l for l in hops), "three lines, hop 1 to 3 (%d)" % len(hops))
if len(hops) != 3: [print("       " + h[:160]) for h in hops]
r1.send("TOOL now\r"); both_wait(r2, "sho: Done. The directory", 20); quiet()
check(not any("<tool_call" in l for l in r2.all_lines()), "another hako's tool calls are not shown or shared as its words", r2)
r2.send(":provider anthropic\r"); r2.pump(1.0)
check(any("not signed in to anthropic yet: :login anthropic" in l for l in r2.lines()), "a switch to a provider with no sign-in says so then, not at the next turn", r2)
check(any("this hako only: another works in this folder" in l for l in r2.lines())
      and all("ai_provider=mithraeum" in open(os.path.join(dp, "state")).read() for dp, _, fs in os.walk(os.path.join(HOME, ".hako")) if "state" in fs),
      "with another hako in the folder, a switch is this hako's alone: the folder keeps its provider", r2)
check(both_wait(r1, "sho2 is claude now", 10), "and the other is told it was renamed", r1)
r2.send("next line\r"); r2.pump(2.0)
check(any("not signed in to anthropic. Run :login anthropic" in l for l in r2.lines()), "the turn's error names the : command", r2)
os.kill(r2.pid, signal.SIGKILL); os.waitpid(r2.pid, 0); r1.pump(1.0)    # its terminal closed: no :q, its file stays behind (reaped, as a shell would)
check(both_wait(r1, "claude left this chat", 10), "a hako that goes is said to have left, without a key pressed", r1)
r1.send(":agents\r"); r1.pump(0.8)
check(any("on this session (1)" in l for l in r1.lines()), "a hako that quit leaves the list", r1)
r1.close()

print("§delegate a subagent: its own chat, read only unless auto, no nesting, a time limit")
def sess_rows():
    out = []
    for dp, _, fs in os.walk(os.path.join(HOME, ".hako", "projects")):
        for f in fs:
            if f.endswith(".jsonl"): out.append(open(os.path.join(dp, f)).read())
    return out
def state_sid():
    for dp, _, fs in os.walk(os.path.join(HOME, ".hako", "projects")):
        if "state" in fs:
            m = re.search(r"session_id=(\w+)", open(os.path.join(dp, "state")).read())
            if m: return m.group(1)
    return ""
def turned(r, secs=40):
    """This turn is over: one more "worked for" than at the last call. The answer's own words stand there from the turn
    before, so waiting for them looked while the subagent still ran (12-29)"""
    was, end = getattr(r, "turns", 0), time.time() + secs
    while time.time() < end and sum("worked for" in l for l in r.all_lines()) <= was: r.pump(0.1)
    r.turns = sum("worked for" in l for l in r.all_lines())
r = start(auto=False)
r.send("hello\r"); turned(r); settle(r)
sid = state_sid()
r.send("DELEGATE please\r"); asks(r); r.send("\r")
turned(r); settle(r)
logs = sess_rows()
check(any("subagent sho-sub (mithraeum hako-sho, read only" in l and "Okay, here is the list" in l for l in r.all_lines() + logs),
      "delegate runs the task in a subagent and its answer comes back", r)
check(any('"by":"sho-sub"' in x and "SUBTASK what files are here" in x for x in logs) and state_sid() == sid
      and not any('"by":"sho-sub"' in x and '"content":"hello"' in x for x in logs),
      "the subagent has a chat of its own, named for this hako, and leaves the folder's state alone")
r.send("DELEGATE NAMED please\r"); asks(r); r.send("\r")
turned(r); settle(r)
check(any("sho2 is not a model of this provider" in x and "Okay, here is the list" in x for x in sess_rows()),
      "a hako's name given as the model runs the subagent on this model")
def state_model():
    for dp, _, fs in os.walk(os.path.join(HOME, ".hako")):
        if "state" in fs:
            m = re.search(r"ai_model=(\S+)", open(os.path.join(dp, "state")).read())
            if m and m.group(1) != "hako-sho": return m.group(1)
    return "hako-sho"
r.send("DELEGATE PICKED please\r"); asks(r); r.send("\r")
turned(r); settle(r)
check(any("subagent sho-sub (mithraeum hako-koi" in x for x in sess_rows()) and state_model() == "hako-sho",
      "a subagent on another model leaves the saved model alone (%s)" % state_model())
r.send("DELEGATE WRITE please\r"); asks(r); r.send("\r")
turned(r); settle(r)
check(not os.path.exists(os.path.join(PROJ, "sub.txt")) and any("plan mode is on" in x for x in sess_rows()),
      "outside auto mode the subagent changes nothing (it reads only)")
r.send("DELEGATE TWICE please\r"); asks(r); r.send("\r")
turned(r); settle(r)
check(any("cannot start another one" in x for x in sess_rows()), "a subagent cannot start another one")
r.close()
os.environ["HAKO_SUB_SECS"] = "3"
r = start()                                  # auto mode: no approval, and its subagent may write
r.send("DELEGATE WRITE please\r"); turned(r); settle(r)
check(os.path.exists(os.path.join(PROJ, "sub.txt")), "in auto mode the subagent may change files")
t0 = time.time(); r.send("DELEGATE LONG please\r")
try: r.wait_for("ran past its time limit", 30)
except SystemExit: pass
check(any("ran past its time limit" in l for l in r.all_lines()) and time.time() - t0 < 20,
      "a subagent past its time limit is stopped (%.0fs)" % (time.time() - t0), r)
os.environ.pop("HAKO_SUB_SECS")
r.close()

# ---- 3t. your lines on a band of their own (12-13, the user: "distinguish everything a lot
# better"). Its shade comes from the terminal's ground, asked once at start; a terminal that
# does not say gets no band (a dark band on a light ground would hide the text)
def user_row(r, text):
    rows = sorted(r.screen.buffer)
    for y in rows:
        line = "".join(r.screen.buffer[y][x].data for x in range(COLS))
        if line.startswith("\u203a") and text in line: return y, line
    return None, ""
def bg_at(r, y, x): return r.screen.buffer[y][x].bg
fresh()
r = Run(answer=b"\x1b]10;rgb:d4d4/d4d4/d4d4\x1b\\\x1b]11;rgb:1e1e/1e1e/1e1e\x1b\\\x1b[?62;22c")
r.wait_for("Trust this directory", 10); r.send("y\r"); r.wait_for("\u25b6\u25b6", 10)
r.send("hello band\r"); r.wait_for("worked for", 20); settle(r)
y, line = user_row(r, "hello band")
check(y is not None and bg_at(r, y, 0) == "353535" and bg_at(r, y, COLS - 1) == "353535",
      "your line sits on a band across the row, a shade lighter than a dark ground (%s .. %s)"
      % ((bg_at(r, y, 0), bg_at(r, y, COLS - 1)) if y is not None else ("no row", "")), r)
check(y is not None and r.screen.buffer[y][3].bold, "and in bold", r)
check(y is not None and bg_at(r, y + 1, 0) == "default", "the reply under it is not on the band", r)
r.send("and again\r"); r.wait_for("and again", 20); r.wait_for("worked for", 20); settle(r)
y2, _ = user_row(r, "and again")
above = "".join(r.screen.buffer[y2 - 1][x].data for x in range(COLS)).strip() if y2 else "x"
check(y2 is not None and above == "", "a new turn has room above it (%r)" % above, r)
r.send("\x1b]11;rgb:0000/0000/0000\x07"); r.pump(0.5); r.send("zq"); r.pump(0.5)
check(any(l.startswith("> zq") for l in r.screen.display) and not any("rgb" in l for l in r.screen.display),
      "a color answer arriving late is swallowed, not typed", r)
r.close()
fresh()                                      # keys typed while the terminal is asked: the asking read them and threw them away
r = Run(answer=b"\x1b]10;rgb:d4d4/d4d4/d4d4\x1b\\\x1b]11;rgb:1e1e/1e1e/1e1e\x1b\\\x1b[?62;22c", ahead=b"y\r")
check(r.wait_for("\u25b6\u25b6", 10, fatal=False) and any("trusted." in l for l in r.lines()),
      "keys typed while hako asks the terminal its colors still reach it: the trust prompt took the y typed then", r)
r.close()
fresh()                                      # and an arrow key, an escape sequence like the answers around it
r = Run(answer=b"\x1b]10;rgb:d4d4/d4d4/d4d4\x1b\\\x1b]11;rgb:1e1e/1e1e/1e1e\x1b\\\x1b[?62;22c", ahead=b"\x1b[A\r")
check(r.wait_for("\u25b6\u25b6", 10, fatal=False) and any("trusted." in l for l in r.lines()),
      "an arrow key typed then is kept whole: up to yes, enter", r)
r.close()
r = start()                                  # this terminal never says its ground
r.send("hello plain\r"); r.wait_for("worked for", 20); settle(r)
y, _ = user_row(r, "hello plain")
check(y is not None and bg_at(r, y, 0) == "default" and bg_at(r, y, COLS - 1) == "default",
      "a terminal that does not say its ground, on a machine whose look is not known, gets no band", r)
r.close()
fresh(); open(os.path.join(HOME, ".hakorc"), "a").write("term_bg=light\n")
r = Run(); r.wait_for("Trust this directory", 10); r.send("y\r"); r.wait_for("\u25b6\u25b6", 10)
r.send("hello light\r"); r.wait_for("worked for", 20); settle(r)
y, _ = user_row(r, "hello light")
check(y is not None and bg_at(r, y, 0) == "e6e6e6" and b"\x1b]11;?" not in r.raw,
      "term_bg in the rc sets the band, a shade darker on a light ground, and nothing is asked", r)
r.close()
if sys.platform == "darwin":                 # Rex says no color; on auto it turns with the Mac (12-20)
    fresh(); open(LOOK, "w").write("dark")
    r = start()
    r.send("hello dusk\r"); r.wait_for("worked for", 20); settle(r)
    y, _ = user_row(r, "hello dusk")
    check(y is not None and bg_at(r, y, 0) == "343434" and bg_at(r, y, COLS - 1) == "343434",
          "a terminal that does not say its ground, on a Mac in dark mode: the band a shade lighter than dark (%s)"
          % (bg_at(r, y, 0) if y is not None else "no row"), r)
    open(LOOK, "w").write("light"); time.sleep(2.2)
    r.send("hello dawn\r"); r.wait_for("hello dawn", 20); r.wait_for("worked for", 20); settle(r)
    y2, _ = user_row(r, "hello dawn")
    check(y2 is not None and bg_at(r, y2, 0) == "e6e6e6",
          "the Mac turned light: your next line is on a band a shade darker than light (%s)"
          % (bg_at(r, y2, 0) if y2 is not None else "no row"), r)
    r.close()
    os.remove(LOOK)

shutil.rmtree(WORK, ignore_errors=True)
print("RESULT:", "PASS" if ok else "FAIL"); sys.exit(0 if ok else 1)

#!/usr/bin/env python3
"""Drive `hako --pipe` exactly the way hake's Rei pane (hako-edit) does, and
assert the contract between them. hako serves the wire, so the check lives here
and runs in this repo's gate: a change that breaks the Rei pane fails here, before
it ships, and a change in the editor is not a failure here (moved from hako-edit
12-09, where its gate built this repo's working tree to run it).

This exists because the two halves drifted apart once already and nobody
noticed for a month: the agent emitted `tool_request`/`name` while the editor
sent `permission_response`/`decision` and listened for `permission_request`.
Zero overlap, so every write tool in the Rei pane waited forever with no
prompt. Inspection did not catch it; only running both ends does.

No model, no network, no credentials: the agent is pointed at the fake engine
in tools/tty/fakehakm.py via $HAKO_HAKM.

    make test-pipe
    python3 tools/pipe-conformance.py [path/to/hako]

Exits non-zero on the first broken expectation.
"""
import json, os, queue, shutil, subprocess, sys, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
CODE = os.path.dirname(HERE)
FAKE = os.path.join(HERE, "tty", "fakehakm.py")
HAKO = sys.argv[1] if len(sys.argv) > 1 else os.path.join(CODE, "hako")

import tempfile
_WORK = tempfile.mkdtemp(prefix="hakopipe-")
HOME = os.path.join(_WORK, "home")
PROJ = os.path.join(_WORK, "proj")

fails = []
def check(cond, what):
    print(("  ok   " if cond else "  FAIL ") + what)
    if not cond: fails.append(what)

def setup():
    shutil.rmtree(HOME, ignore_errors=True); shutil.rmtree(PROJ, ignore_errors=True)
    os.makedirs(os.path.join(HOME, ".hako", "models", "hako-sho"))
    os.makedirs(PROJ)
    open(os.path.join(HOME, ".hako", "models", "hako-sho", "hako-sho.mlf2"), "w").write("fake")
    # tool gate ON: the approval round trip is the whole point of this script
    open(os.path.join(HOME, ".hakorc"), "w").write(
        "ai_provider=mithraeum\nai_model=hako-sho\nshow_splash=0\nai_auto_approve=0\n")
    open(os.path.join(PROJ, "alpha.txt"), "w").write("a\n")
    # the pane runs against a trusted project; trust is a tty prompt otherwise
    pdir = os.path.join(HOME, ".hako", "projects")
    os.makedirs(pdir, exist_ok=True)

def main():
    if not os.path.exists(FAKE):
        print("missing fake engine:", FAKE); return 2
    if not os.path.exists(HAKO):
        print("missing hako binary:", HAKO, "(build hako-code first)"); return 2
    setup()
    # SSH_CONNECTION: :login below must not open a browser
    flog = os.path.join(HOME, "fake.log")      # what the model was given
    env = dict(os.environ, HOME=HOME, HAKO_HAKM=FAKE, FAKE_LOG=flog, TERM="dumb", SSH_CONNECTION="127.0.0.1 1 127.0.0.1 2")
    env.pop("OPENAI_API_KEY", None)
    p = subprocess.Popen([HAKO, "--pipe"], cwd=PROJ, env=env,
                         stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.DEVNULL, text=True, bufsize=1)

    seen, raw = [], []
    def send(obj):
        p.stdin.write(json.dumps(obj) + "\n"); p.stdin.flush()

    # a reader thread, so a quiet agent times out instead of blocking readline forever
    lines = queue.Queue()
    threading.Thread(target=lambda: [lines.put(l) for l in iter(p.stdout.readline, "")] + [lines.put(None)],
                     daemon=True).start()

    def pump(pred, secs=25):
        """Read events until pred(event) is true; returns it or None."""
        end = time.time() + secs
        while time.time() < end:
            try: line = lines.get(timeout=max(0.05, end - time.time()))
            except queue.Empty: return None
            if line is None: return None
            line = line.strip()
            if not line: continue
            try: ev = json.loads(line)
            except Exception: raw.append(line); continue
            seen.append(ev)
            if pred(ev): return ev
        return None

    # 1. every line the agent writes must be one JSON object with a "type"
    init = pump(lambda e: e.get("type") in ("init", "message", "system"), 20)
    check(init is not None, "the agent emits a typed JSON event on startup")
    first_init = next((e for e in seen if e.get("type") == "init"), None)
    check(first_init is not None and first_init.get("protocol") == 2,
          "init declares protocol 2 — the pane reads it (got %r)" % (first_init or {}).get("protocol"))

    # 2. trust, so tools are allowed at all
    send({"type": "slash", "cmd": ":trust"})
    time.sleep(0.6)

    # 3. a prompt that makes the fake engine call a tool
    STEER = 'STEERED in "pipe"\nand a second line'      # as said, not as the wire escapes it
    send({"type": "prompt", "text": "TOOL please"})
    t_ask = time.time()

    req = pump(lambda e: e.get("type") == "tool_request", 25)
    check(req is not None, "a gated tool produces tool_request (not permission_request)")
    # It used to wait 5 s for a keyboard reader that --pipe does not have.
    check(time.time() - t_ask < 3.0, "the approval request arrives promptly (%.1fs)" % (time.time() - t_ask))
    if req:
        check("id" in req, "tool_request carries an id to answer")
        check("name" in req, "tool_request carries name (not 'tool')")
        for f in ("kind", "subject"):
            check(f in req, "tool_request carries %s, which the pane renders" % f)

        # 3b. said while the approval waits: a steer goes into this turn after the tool,
        # a prompt waits for the next (the approval loop used to drop both)
        send({"type": "steer", "text": STEER})
        send({"type": "prompt", "text": "AFTER the turn"})

        # 4. answer it the way hake does
        send({"type": "approve", "id": req["id"], "answer": "y"})

        end = pump(lambda e: e.get("type") in ("tool_end", "done"), 25)
        check(end is not None and end.get("type") == "tool_end",
              "approving runs the tool and reports tool_end")

    done = pump(lambda e: e.get("type") in ("done", "message", "ai"), 25)
    check(done is not None, "the turn completes after the tool")
    dones = lambda: sum(1 for e in seen if e.get("type") == "done")
    said = lambda t: os.path.exists(flog) and ("[user] %s\n" % t) in open(flog).read()
    pump(lambda e: e.get("type") == "done" and said("AFTER the turn"), 25)
    fl = open(flog).read() if os.path.exists(flog) else ""
    check("(sent while you were working) " + STEER in fl, "a steer said mid-turn reaches the model in that turn")
    check(any(e.get("type") == "message" and e.get("role") == "user" and e.get("text") == STEER for e in seen),
          "and the pane hears it said, where the turn read it")
    check(said("AFTER the turn"), "a prompt sent while the approval waited runs next, not lost")
    send({"type": "steer", "text": "IDLE steer"})
    pump(lambda e: e.get("type") == "done" and said("IDLE steer"), 25)
    check(said("IDLE steer"), "a steer with no turn running is a prompt")

    at = len(seen)
    send({"type": "prompt", "text": "SAYFIRST please"})
    ev = pump(lambda e: e.get("type") in ("tool_request", "done"), 25) or {}
    if ev.get("type") == "tool_request":
        send({"type": "approve", "id": ev["id"], "answer": "y"})
        pump(lambda e: e.get("type") == "done", 25)
    said_first = [i for i, e in enumerate(seen[at:]) if e.get("type") == "message" and e.get("role") == "ai" and "look at the files first" in e.get("text", "")]
    tools = [i for i, e in enumerate(seen[at:]) if e.get("type") in ("tool_request", "tool_start")]
    check(len(said_first) == 1 and tools and said_first[0] < tools[0] and "tool_call" not in seen[at + said_first[0]]["text"],
          "what a model says before its tool call comes once, before the tool, without the call (%d times)" % len(said_first))

    # 12-22: a reply over 4 KB reached the pane cut: one message, all of it
    send({"type": "prompt", "text": "BIGREPLY please"})
    big = pump(lambda e: e.get("type") == "message" and e.get("role") == "ai" and "Paragraph 001" in e.get("text", ""), 25)
    n = big.get("text", "").count("Paragraph ") if big else 0
    check(n == 120, "a 10 KB reply comes whole (%d of 120 paragraphs)" % n)
    pump(lambda e: e.get("type") == "done", 25)

    # 12-22: what is said reaches the model as it was said: the text went in with its JSON escapes
    # still on (a quote as \\", a line break as \\n), and a line over 4 KB never went in at all
    for text, what in (('say "hi" to C:\\new\nand \u00e9, a tab\there', "a prompt with quotes, a backslash and a line break arrives as typed"),
                       ("a long one: " + " ".join("w%04d" % i for i in range(4000)) + ' "end"', "and one of 24 KB arrives whole")):
        send({"type": "prompt", "text": text})
        pump(lambda e: e.get("type") == "done", 15)
        check(said(text), what)

    # 12-22: the question says what runs, whichever names the model gave its parts: an edit written
    # with old_string and new_string came without its diff, a delegate's prompt and a memory not at all,
    # and a command with the escapes of its JSON on
    def asked(name, args):
        send({"type": "prompt", "text": "CALLS " + json.dumps([[name, args]])})
        q = pump(lambda e: e.get("type") == "tool_request", 15) or {}
        if q: send({"type": "approve", "id": q["id"], "answer": "n"})
        pump(lambda e: e.get("type") == "done", 15)
        return q
    q = asked("edit_file", {"file_path": "alpha.txt", "old_string": "a", "new_string": "b"})
    check(q.get("subject") == "alpha.txt" and "- a" in q.get("diff", "") and "+ b" in q.get("diff", ""), "an edit by other names is asked about with its diff (%r)" % q.get("diff"))
    q = asked("write_file", {"filepath": "new.txt", "body": "hi there"})
    check(q.get("subject") == "new.txt" and "+ hi there" in q.get("diff", ""), "a file by other names with its path and text (%r)" % q.get("subject"))
    cmd = 'grep -n "a b" alpha.txt\necho "done"'
    check(asked("run_shell", {"cmd": cmd}).get("subject") == cmd, "a command as it runs, quotes and lines")
    check(asked("delegate", {"prompt": "look around"}).get("subject") == "look around", "a subagent with its task")
    q = asked("remember", {"text": "push to main"})
    check(q.get("subject") == "push to main" and q.get("kind") == "write", "a memory with what is remembered, and not as a read (%r)" % q.get("kind"))
    check(not asked("todo", {"items": "[ ] one"}), "and the plan on screen is not a question")

    # 12-22: a stop was read only between tools: a command ran on to its end, and the turns
    # after it were over as they began (the flag was never put down)
    for text, what in (("SLEEPCMD please", "a stop ends a running command"), ("SLOW please", "and a reply that has not begun")):
        send({"type": "prompt", "text": text})
        if "CMD" in text:
            ev = pump(lambda e: e.get("type") == "tool_request", 15)
            if ev: send({"type": "approve", "id": ev["id"], "answer": "y"})
        time.sleep(0.8)
        t_stop = time.time()
        send({"type": "stop"})
        pump(lambda e: e.get("type") == "done", 25)
        check(time.time() - t_stop < 4, "%s (%.1fs)" % (what, time.time() - t_stop))
    # 12-23: what was left of the reply ran on after a stop, a file written after it; and a
    # question that was waiting went on waiting
    late = lambda: [f for f in ("late.txt", "later") if os.path.exists(os.path.join(PROJ, f))]
    batch = "BATCH " + json.dumps([["run_shell", {"cmd": "sleep 9"}], ["write_file", {"path": "late.txt", "content": "x"}], ["run_shell", {"cmd": "touch later"}]])
    took = []                                # it waited out the rest of a second of silence
    for i in range(4):
        send({"type": "slash", "cmd": ":auto on"}); pump(lambda e: e.get("type") == "done", 5)
        send({"type": "prompt", "text": batch}); pump(lambda e: e.get("type") == "tool_start", 15)
        time.sleep(0.25 * (i + 1)); t_stop = time.time()
        send({"type": "stop"}); pump(lambda e: e.get("type") == "done", 6); took.append(time.time() - t_stop)
    check(sorted(took)[-2] < 0.45, "a stop ends a command that prints nothing at once (%s s)" % ", ".join("%.2f" % x for x in took))
    for mode, text, until, what in (("on", batch, "tool_start", "a stop ends the reply's other calls with the running one"),
                                    ("off", batch, "tool_request", "at an approval it ends the question and asks no other"),
                                    ("off", "ASK me", "choice_request", "and it ends a question of the model's")):
        send({"type": "slash", "cmd": ":auto " + mode}); pump(lambda e: e.get("type") == "done", 5)
        send({"type": "prompt", "text": text}); pump(lambda e: e.get("type") == until, 15)
        time.sleep(0.4); n, t_stop = len(seen), time.time()
        send({"type": "stop"}); over = pump(lambda e: e.get("type") == "done", 6)
        more = [e["type"] for e in seen[n:] if e.get("type", "").endswith("_request")]
        check(over is not None and not more and not late(), "%s (%.1fs%s)" % (what, time.time() - t_stop, "".join(", " + x for x in more + late())))
    # a front end that says no to what it showed as it stops: nobody waits for that any more
    ask = lambda e: e.get("type") == "tool_request"
    send({"type": "prompt", "text": "TOOL please"}); first = pump(ask, 15) or {}
    send({"type": "stop"}); send({"type": "approve", "id": first.get("id"), "answer": "n"}); pump(lambda e: e.get("type") == "done", 6)
    send({"type": "prompt", "text": "TOOL again"}); q = pump(ask, 15); n = len(seen); pump(lambda e: False, 0.6)
    check(q is not None and len(seen) == n, "a no that came with the stop is not the next question's answer")
    if q: send({"type": "approve", "id": q["id"], "answer": "y"}); pump(lambda e: e.get("type") == "done", 15)
    send({"type": "prompt", "text": "AFTER the stop"})
    back = pump(lambda e: e.get("type") == "message" and e.get("role") == "ai", 15)
    check(said("AFTER the stop") and back is not None, "and the next prompt is answered")
    pump(lambda e: e.get("type") == "done", 15)

    # 5. a picker over the pipe: :provider must emit a choice_request the pane can
    # render, and an answer must resolve it (this is how :model/:provider/:sessions
    # work in the Rei pane — hako cannot draw a tty popup over --pipe).
    send({"type": "slash", "cmd": ":provider"})
    cr = pump(lambda e: e.get("type") == "choice_request", 20)
    check(cr is not None, "a picker command emits choice_request")
    if cr:
        check("id" in cr, "choice_request carries an id to answer")
        check(isinstance(cr.get("options"), list) and len(cr["options"]) > 0,
              "choice_request carries a non-empty options list")
        # answer with a 1-based index; the turn should settle (done/message)
        send({"type": "choice", "id": cr["id"], "answer": "1"})
        settled = pump(lambda e: e.get("type") in ("done", "message", "system"), 20)
        check(settled is not None, "answering a choice_request resolves the command")

    # 12-25, the phone: a local model wrote a file, then the same file again until the turn was
    # stopped for repeating, minutes each time; and a file that ran past the window was asked for
    # once more with the cut half still in the chat, then the turn ended without a word
    def writes(text):
        n0 = len(seen)
        send({"type": "prompt", "text": text})
        end = time.time() + 20
        while time.time() < end:
            q = pump(lambda e: e.get("type") in ("tool_request", "done"), 15)
            if not q or q["type"] == "done": break
            send({"type": "approve", "id": q["id"], "answer": "y"})
        ev = seen[n0:]
        return [e.get("display", "") for e in ev if e.get("type") == "tool_end"], " ".join(e.get("text", "") for e in ev if e.get("type") == "message" and e.get("role") != "user")
    ends, words = writes("AGAIN please")
    check(len(ends) == 2 and ends[0].startswith("wrote") and "no change" in ends[1] and "stopped" not in words,
          "a file written twice over is written once, and the turn ends well (%r, %r)" % (ends, words[-90:]))
    ends, words = writes("add sunscreen to the list NOACT")
    check(len(ends) == 1 and "acted.txt" in ends[0], "\"Done.\" with nothing done is not the end of it (%r)" % ends)
    open(os.path.join(PROJ, "kept.txt"), "w").write("milk\neggs\n")
    ends, words = writes("OVERWRITE the list")
    kept = open(os.path.join(PROJ, "kept.txt")).read()
    check("milk" in kept and "sunscreen" in kept and len(ends) == 2 and "already exists" in ends[0],
          "a file it never opened is not written over: it is shown what is in it first (%r, %r)" % (kept, ends))
    open(os.path.join(PROJ, "list.txt"), "w").write("milk\neggs"); open(os.path.join(PROJ, "p.html"), "w").write("<body>\n<p>hi</p>\n</body>\n</html>\n")
    writes("ADDTO list.txt"); writes("ADDTO p.html")
    got = [open(os.path.join(PROJ, f)).read() for f in ("list.txt", "p.html")]
    check(got == ["milk\neggs\nsunscreen\n", "<body>\n<p>hi</p>\nsunscreen\n</body>\n</html>\n"], "an edit with nothing to replace adds to the file, inside a web page's body (%r)" % got)
    ends, words = writes("LOOKAGAIN please")
    check(ends and ends[0].startswith("wrote") and "The change is saved." in words and "stopped" not in words, "looking again and again after a file is saved is not called stopped (%r, %r)" % (ends, words[-90:]))
    # 12-25, the phone, twice in one chat: "can you list the files here" ran list_dir, then "stopped",
    # and the user never got the list in words
    open(os.path.join(PROJ, "seen.txt"), "w").write("call the plumber\n")
    for ask in ("can you list the files here", "try again"):
        ends, words = writes(ask)
        check(len(ends) == 1 and "seen.txt" in words and "list.txt" in words and "Done" not in words, "%s: the list is the answer, at once (%r)" % (ask, words[-90:]))
    ends, words = writes("LOOKDONE what does it say")
    check(len(ends) == 1 and "call the plumber" in words and "done" not in words, "a look that ends in \"done\" is shown (%r)" % words[-90:])
    ends, words = writes("LOOKTWICE what is there")
    check("seen.txt" in words and "stopped" not in words, "asking for the same list again and again ends in the list (%r)" % words[-90:])
    ends, words = writes("CUTOFF once")
    last = open(flog).read().split("---\n")[-3]      # the ask after the cut one
    check(len(ends) == 1 and ends[0].startswith("wrote") and "under " in last and "a line of the file" not in last,
          "a file cut off is asked for again, shorter, the cut half out of the chat (%r)" % ends)
    ends, words = writes("CUTOFF twice")
    check(not ends and "not written" in words, "cut off twice, the turn says that nothing was written (%r)" % words[-120:])

    # 6. a pasted key (:login in the pane): hako asks with input_request and takes the
    # answer. It printed a raw prompt onto the wire and took the next JSON line as the key
    send({"type": "slash", "cmd": ":login openai-api"})
    ir = pump(lambda e: e.get("type") == "input_request", 20)
    check(ir is not None, ":login asks for the key with input_request")
    if ir:
        check(ir.get("hidden") == 1 and "API key" in ir.get("prompt", ""), "the ask names what to paste and says it is hidden")
        send({"type": "answer", "answer": "sk-FAKE-conformance"})
        saved = pump(lambda e: e.get("type") == "message" and "key saved" in e.get("text", ""), 20)
        check(saved is not None, "the answer is taken as the key")
        st = pump(lambda e: e.get("type") == "state", 10)
        check(st is not None and st.get("provider") == "openai-api", "and the provider moves to openai-api")
    pump(lambda e: e.get("type") == "done", 10)
    check(not raw, "every line on the wire is JSON (%s)" % (raw[:2] or "none other"))

    send({"type": "quit"})
    try: p.wait(timeout=10)
    except subprocess.TimeoutExpired: p.kill(); check(False, "quit exits the agent")

    kinds = sorted({e.get("type", "?") for e in seen})
    print("  events seen:", ", ".join(kinds))
    shutil.rmtree(HOME, ignore_errors=True); shutil.rmtree(PROJ, ignore_errors=True)
    print("RESULT:", "PASS" if not fails else "FAIL (%d)" % len(fails))
    return 0 if not fails else 1

if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""An MCP server end to end: hako starts it from ~/.hako/mcp.json, lists its tools to
the model, asks before each call, and brings the answer back. The client had been run
by hand once (06-11) and never since; the first run of this found every check marked
12-22 broken.

No model, no network: the model is tools/tty/fakehakm.py, the server is
tools/tty/fakemcp.py, driven over --pipe as hake's pane does.

    make test-pipe
    python3 tools/mcp-test.py [path/to/hako]
"""
import http.server, json, os, queue, re, shutil, subprocess, sys, tempfile, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
HAKO = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(HERE), "hako")
ENGINE, SERVER = (os.path.join(HERE, "tty", f) for f in ("fakehakm.py", "fakemcp.py"))
WORK = tempfile.mkdtemp(prefix="hakomcp-")
fails = []
def check(cond, what):
    print(("  ok   " if cond else "  FAIL ") + what)
    if not cond: fails.append(what)

class Pane:
    """hako --pipe in a folder of its own, with the servers given"""
    def __init__(self, name, servers, auto=0, rc=""):
        self.home, self.proj = (os.path.join(WORK, name, d) for d in ("home", "proj"))
        weights = os.path.join(self.home, ".hako", "models", "hako-sho")
        os.makedirs(weights); os.makedirs(self.proj)
        open(os.path.join(weights, "hako-sho.mlf2"), "w").write("fake")
        open(os.path.join(self.proj, "alpha.txt"), "w").write("a\n")
        open(os.path.join(self.home, ".hakorc"), "w").write(
            (rc or "ai_provider=mithraeum\nai_model=hako-sho\n") + "show_splash=0\nai_auto_approve=%d\n" % auto)
        self.slog = os.path.join(self.home, "server.log"); self.elog = os.path.join(self.home, "engine.log")
        for s in servers.values(): s.setdefault("env", {})["FAKE_MCP_LOG"] = self.slog
        json.dump({"mcpServers": servers}, open(os.path.join(self.home, ".hako", "mcp.json"), "w"), indent=2)
        env = dict(os.environ, HOME=self.home, HAKO_HAKM=ENGINE, FAKE_LOG=self.elog, TERM="dumb", SSH_CONNECTION="127.0.0.1 1 127.0.0.1 2")
        self.t0 = t = time.time()
        self.p = subprocess.Popen([HAKO, "--pipe"], cwd=self.proj, env=env, stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, bufsize=1)
        self.q, self.seen = queue.Queue(), []
        threading.Thread(target=lambda: [self.q.put(l) for l in iter(self.p.stdout.readline, "")] + [self.q.put(None)], daemon=True).start()
        self.up = self.wait("init") is not None
        self.up_s = time.time() - t
        self.slash(":trust")
    def send(self, o): self.p.stdin.write(json.dumps(o) + "\n"); self.p.stdin.flush()
    def slash(self, cmd): self.send({"type": "slash", "cmd": cmd}); self.wait("done")
    def wait(self, *types, secs=20):
        end = time.time() + secs
        while time.time() < end:
            try: line = self.q.get(timeout=max(0.05, end - time.time()))
            except queue.Empty: return None
            if line is None: return None
            try: ev = json.loads(line)
            except ValueError: continue
            self.seen.append(ev)
            if ev.get("type") in types: return ev
        return None
    def call(self, tool, args="{}", answer="y", secs=20):
        """One turn that calls the tool: (what was asked, what the model got back, seconds)"""
        args = args if isinstance(args, str) else json.dumps(args)
        before, t = len(self.engine()), time.time()
        self.send({"type": "prompt", "text": "MCP %s %s" % (tool, args)})
        ev, asked = self.wait("tool_request", "done", secs=secs), None
        if ev and ev["type"] == "tool_request":
            asked = ev
            self.send({"type": "approve", "id": ev["id"], "answer": answer})
            ev = self.wait("done", secs=secs)
        got = self.engine()[before:]
        got = re.findall(r'<observation tool="[^"]*">(.*?)</observation>', got, re.S)
        return asked, got[-1] if got else "", time.time() - t if ev else 99
    def engine(self): return open(self.elog).read() if os.path.exists(self.elog) else ""
    def server(self): return open(self.slog).read() if os.path.exists(self.slog) else ""
    def close(self):
        try: self.send({"type": "quit"}); self.p.wait(timeout=10)
        except Exception: self.p.kill()

class Model(http.server.BaseHTTPRequestHandler):
    """a model at an address of its own, as the cloud ones are: says "noted", keeps what it was sent.
    Asked for TEXTCALL it writes a server's tool as text, for PICCALL it calls photo, and once blind it
    refuses a request with a picture in it, as a model without eyes does"""
    asked, blind = [], False
    def log_message(self, *a): pass
    def do_GET(self): self.send_response(200); self.end_headers(); self.wfile.write(b'{"data":[{"id":"fake"}]}')
    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers.get("Content-Length") or 0)))
        Model.asked.append((time.time(), body))
        if Model.blind and '"image_url"' in json.dumps(body["messages"]):
            out = b'{"error":{"message":"This model does not support image input","type":"invalid_request_error"}}'
            self.send_response(400); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(out))); self.end_headers()
            self.wfile.write(out); return
        if "PICCALL" in str(body["messages"][-1]["content"]):
            self.send_response(200); self.send_header("Content-Type", "text/event-stream"); self.end_headers()
            call = {"index": 0, "id": "call_1", "type": "function", "function": {"name": "mcp__one__photo", "arguments": "{}"}}
            self.wfile.write(b'data: %s\n\ndata: %s\n\ndata: [DONE]\n\n' % (json.dumps({"choices": [{"delta": {"tool_calls": [call]}}]}).encode(),
                             json.dumps({"choices": [{"delta": {}, "finish_reason": "tool_calls"}]}).encode())); return
        say = '<tool name="mcp__one__echo">\n{"text": "asked in words"}\n</tool>' if "TEXTCALL" in str(body["messages"][-1]["content"]) else "noted"
        self.send_response(200); self.send_header("Content-Type", "text/event-stream"); self.end_headers()
        self.wfile.write(b'data: %s\n\ndata: [DONE]\n\n' % json.dumps({"choices": [{"delta": {"content": say}}]}).encode())

def srv(**env): return {"command": sys.executable, "args": [SERVER], "env": env}

def main():
    for f in (HAKO, ENGINE, SERVER):
        if not os.path.exists(f): print("missing", f); return 2

    a = Pane("ask", {"demo": srv(), "My Server": srv()})
    check(a.up, "hako starts with two servers")
    asked, got, _ = a.call("mcp__demo__echo", {"text": 'two\nlines, a "quote", a \\ and é'})
    system = a.engine().split("\n[user]")[0]
    names = re.findall(r'"name": "(mcp[^"]*)"', system)
    check('"mcp__demo__echo"' in system, "the model is told of the server's tools")
    check(got == 'two\nlines, a "quote", a \\ and é', "the answer reaches the model as the server wrote it (%r)" % got[:60])

    # 12-22: every request with a name outside this is refused by Claude's and OpenAI's APIs, so one
    # such server ended every turn with a 400
    bad = [n for n in names if not re.fullmatch(r"[a-zA-Z0-9_-]{1,64}", n)]
    check(names and not bad, "every tool's name is one a model API takes (%s)" % (bad[:3] or len(names)))
    check(len(set(names)) == len(names), "and no two are the same")
    check(any(n.endswith("paged") for n in names), "tools past the first page of the list are there")
    check('Says it back.\\nA second line, with a \\"quoted\\" word' in system, "a description is not escaped twice")
    dotted = next((n for n in names if "demo" in n and "query" in n), "mcp__demo__db.query")
    check(a.call(dotted)[1] == "this is db.query", "a renamed tool is called by the server's own name")
    spaced = next((n for n in names if "Server" in n and n.endswith("echo")), "mcp__My Server__echo")
    check(a.call(spaced, {"text": "other"})[1] == "other", "a server with a space in its name works")
    long = next((n for n in names if "goes_on" in n), "none")
    check(a.call(long)[1].startswith("this is a_tool_whose"), "a tool with an eighty character name works")

    # what the server says back
    _, got, s = a.call("mcp__demo__lookup", {"id": 7}, secs=8)
    check("record seven" in got and s < 5, "an answer holding an id of its own is still the answer (%.1f s, %r)" % (s, got[:60]))
    _, got, _ = a.call("mcp__demo__ask", secs=8)
    check(got == "ponged", "a ping from the server is answered, and not taken for the answer (%r)" % got[:60])
    _, got, _ = a.call("mcp__demo__fail")
    check(got.startswith("error:") and "no such issue: 41" in got, "an error says what the server said (%r)" % got[:60])
    _, got, _ = a.call("mcp__demo__sad")
    check(got == "error: the disk is full", "a result marked as an error reads as one (%r)" % got[:60])
    _, got, _ = a.call("mcp__demo__shot")
    check("the page is blue" in got and "image/png" in got and len(got) < 400, "a picture is named beside the text (%r)" % got[:90])
    _, got, _ = a.call("mcp__demo__photo")
    check("image/png" in got and len(got) < 400, "a picture alone is not sent as 300 KB of text (%d characters)" % len(got))
    _, got, _ = a.call("mcp__demo__echo", '{\n  "text": "spread\\nout"\n}')
    check(got == "spread\nout" and "BADLINE" not in a.server(), "arguments written over several lines go as one (%r)" % got[:60])
    _, got, s = a.call("mcp__demo__chatty", {"seconds": 1})
    check(got == "talked it through", "a server that talks while it works is waited for (%.1f s, %r)" % (s, got[:60]))
    a.call("mcp__demo__big", {"mb": 6})
    _, got, _ = a.call("mcp__demo__echo", {"text": "still here"}, secs=8)
    check(got == "still here", "and works on after an answer of 6 MB (%r)" % got[:60])

    # the question before it runs
    asked, _, _ = a.call("mcp__demo__echo", {"text": "rm -rf everything"})
    check(asked and "rm -rf everything" in asked.get("subject", ""), "the question shows what the tool is given (%r)" % (asked or {}).get("subject"))
    check(asked and asked.get("kind") == "tool", "and does not call it a read (%r)" % (asked or {}).get("kind"))
    a.send({"type": "prompt", "text": "TOOL please"})              # list_dir, then "always read"
    ev = a.wait("tool_request")
    if ev: a.send({"type": "approve", "id": ev["id"], "answer": "a"}); a.wait("done")
    asked, _, _ = a.call("mcp__demo__echo", {"text": "after always read"})
    check(asked is not None, "always reading in this project does not let a server's tools run unasked")
    a.call("mcp__demo__echo", {"text": "always"}, answer="a")
    check(a.call("mcp__demo__echo", {"text": "again"})[0] is None, "always, said to one tool, holds for that tool")
    check(a.call("mcp__demo__sad")[0] is not None, "and for no other")
    _, got, _ = a.call("mcp__demo__sad", answer="n")
    check("denied" in got, "a no is a no")

    # a stop
    a.send({"type": "prompt", "text": 'MCP mcp__demo__slow {"seconds": 12}'})
    ev = a.wait("tool_request")
    if ev: a.send({"type": "approve", "id": ev["id"], "answer": "y"})
    time.sleep(1); t = time.time(); a.send({"type": "stop"})
    ended = a.wait("done", secs=20)
    check(ended and time.time() - t < 2, "a stop ends the call now, not when the server is done (%.1f s)" % (time.time() - t))
    time.sleep(0.3)
    check('"notifications/cancelled"' in a.server(), "and the server is told")
    check(a.call("mcp__demo__echo", {"text": "next"})[1] == "next", "the next call is answered by its own answer")

    # one turn: "what is on the page now" between clicks is asked the same way each time, and
    # was refused as a loop; the same call over and over with nothing between still is
    b = Pane("auto", {"demo": srv()}, auto=1)
    clicks = [c for i in range(6) for c in (["mcp__demo__echo", {"text": "click %d" % i}], ["mcp__demo__peek", {}])]
    b.send({"type": "prompt", "text": "CALLS " + json.dumps(clicks)}); b.wait("done", secs=40)
    n = b.server().count('"name": "peek"')
    check(n == 6, "the same question between other calls is asked each time (%d of 6)" % n)
    b.send({"type": "prompt", "text": "CALLS " + json.dumps([["mcp__demo__peek", {}]] * 9)}); b.wait("done", secs=40)
    n = b.server().count('"name": "peek"') - n
    check(1 <= n <= 5, "asked over and over it is stopped (%d of 9 ran)" % n)
    b.close()

    # a subagent of a hako that asks may only read, and it ran a server's tool with nobody asked
    n = a.server().count('"tools/call"')
    asked, got, _ = a.call("delegate", {"task": "MCP mcp__demo__db_query {}"}, secs=60)
    check(asked and got.startswith("subagent") and a.server().count('"tools/call"') == n,
          "a read-only subagent does not run a server's tool (%r)" % got[:80])

    # plan mode changes nothing
    a.slash(":mode plan")
    n = a.server().count('"tools/call"')
    _, got, _ = a.call("mcp__demo__db_query")
    check("plan mode" in got and a.server().count('"tools/call"') == n, "plan mode does not run a server's tool (%r)" % got[:60])
    check(a.call("mcp__demo__peek")[1] == "this is peek", "but one marked read-only may, once allowed")
    a.close()

    # 12-22: hako's prompt waited for every server in turn, ten seconds for one that says nothing
    model = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Model)
    threading.Thread(target=model.serve_forever, daemon=True).start()
    rc = "ai_provider=custom\nai_endpoint=http://127.0.0.1:%d/v1\nai_api_key=sk-FAKE-mcp-test\nai_model=fake\n" % model.server_port
    late = {"one": srv(FAKE_MCP_START="2"), "two": srv(FAKE_MCP_START="2"), "far": {"url": "https://example.com/mcp"}}
    c = Pane("late", late, rc=rc)
    check(c.up and c.up_s < 1.5, "hako is up before its servers are (%.1f s, they take 2)" % c.up_s)
    c.slash(":mcp")
    said = " ".join(e.get("text", "") for e in c.seen)
    check("[starting] one" in said and "[failed] far: it names no command" in said, ":mcp says who is still starting, and who never will (%r)" % said[-160:])
    c.send({"type": "prompt", "text": "hello"}); c.wait("done")
    at, body = Model.asked[-1] if Model.asked else (0, {})
    names = [t.get("function", {}).get("name", "") for t in body.get("tools", [])]
    check("mcp__one__echo" in names and "mcp__two__echo" in names, "a turn asked meanwhile waits for their tools (%d of them)" % len(names))
    check(time.time() - c.t0 < 3.6, "both start at once: the slowest is the wait (%.1f s for two of 2)" % (time.time() - c.t0))
    c.slash(":mcp")
    check("[ok] one, 14 tools" in " ".join(e.get("text", "") for e in c.seen), "and then they are up")
    c.close()
    n = len(Model.asked)
    d = Pane("stop", {"slow": srv(FAKE_MCP_START="8")}, rc=rc)
    d.send({"type": "prompt", "text": "hello"}); time.sleep(0.6)
    t = time.time(); d.send({"type": "stop"}); ended = d.wait("done")
    check(ended and time.time() - t < 2 and len(Model.asked) == n, "a stop ends the wait (%.1f s)" % (time.time() - t))
    t = time.time(); d.close()
    check(time.time() - t < 2 and d.p.returncode == 0, "and quitting does not wait for a server either (%.1f s)" % (time.time() - t))

    # 12-26: a model that takes its tools as text (:toolmode prose, a Claude sign-in) was told of none of them
    e = Pane("text", {"one": srv(FAKE_MCP_START="1")}, rc=rc)
    check(e.up and e.up_s < 0.9, "with tools as text hako is up before its server is, too (%.1f s, it takes 1)" % e.up_s)
    e.slash(":toolmode prose")
    e.send({"type": "prompt", "text": "TEXTCALL"})
    ev = e.wait("tool_request", "done")
    told = lambda: next((m["content"] for m in Model.asked[-1][1]["messages"] if m["role"] == "system"), "")
    body, system = Model.asked[-1][1], told()
    at = [system.find(w) for w in ("  delegate(task", '{"type": "function", "function": {"name": "mcp__one__echo"', '"properties":{"text":{"type":"string"}', "Tool names are EXACTLY")]
    check("tools" not in body and at == sorted(at) and at[0] > 0, "tools as text: the server's are in the prompt, after hako's own, with their arguments (%s)" % at)
    check(ev and ev["type"] == "tool_request" and "asked in words" in ev.get("subject", ""), "one called as text is asked about (%r)" % (ev or {}).get("subject"))
    if ev and ev["type"] == "tool_request": e.send({"type": "approve", "id": ev["id"], "answer": "y"}); e.wait("done")
    last = str(Model.asked[-1][1]["messages"][-1]["content"])
    check("asked in words" in last and "<observation" in last and '"tools/call"' in e.server(), "it runs, and its answer goes back to the model (%r)" % last[:80])
    json.dump({"mcpServers": {"two": srv(FAKE_MCP_LOG=e.slog)}}, open(os.path.join(e.home, ".hako", "mcp.json"), "w"))
    e.slash(":mcp reload"); e.send({"type": "prompt", "text": "again"}); e.wait("done")
    check('"name": "mcp__two__' in told() and '"name": "mcp__one__' not in told(), "other servers after :mcp reload: the model is told of theirs, and of the old ones no more")
    e.close()

    f = Pane("pic", {"one": srv()}, auto=1, rc=rc)
    n = len(Model.asked)
    f.send({"type": "prompt", "text": "PICCALL"}); f.wait("done")
    sent = Model.asked[-1][1]["messages"]; tail = sent[-2:]
    url = next((c["image_url"]["url"] for c in tail[-1]["content"] if c.get("type") == "image_url"), "") if isinstance(tail[-1]["content"], list) else ""
    check(len(Model.asked) == n + 2 and tail[0]["role"] == "tool" and "[image #1] (image/png, 219 KB)" in tail[0]["content"], "a tool's picture is named in its answer (%r)" % str(tail[0]["content"])[:80])
    check(tail[-1]["role"] == "user" and url.startswith("data:image/png;base64,iVBOR") and len(url) > 290000, "and the model gets it, right after (%d characters)" % len(url))
    shown = " ".join(ev.get("text", "") for ev in f.seen if ev["type"] == "tool_result")
    check("[image #1]" in shown, "a page is told which picture it is (%r)" % shown[:60])
    Model.blind = True; n = len(Model.asked)
    f.send({"type": "prompt", "text": "and now?"}); f.wait("done")
    said = " ".join(e.get("text", "") for e in f.seen)
    check(len(Model.asked) == n + 2 and "image_url" not in json.dumps(Model.asked[-1][1]["messages"]) and "did not take the picture" in said and "noted" in said,
          "a model that refuses pictures is asked again with the words (%d requests)" % (len(Model.asked) - n))
    f.send({"type": "prompt", "text": "PICCALL"}); f.wait("done")
    check("Only its text can be read here" in str(Model.asked[-1][1]["messages"][-1]["content"]), "and from then on gets no more of them")
    Model.blind = False; f.close()

    print("RESULT:", "PASS" if not fails else "FAIL (%d)" % len(fails))
    shutil.rmtree(WORK, ignore_errors=True)
    return 0 if not fails else 1

if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""A stand-in MCP server over stdio, for tools/mcp-test.py: one JSON-RPC message a
line, written the way the official SDKs write them (the TypeScript one puts the
result first and the id last), so hako's client meets real shapes with nothing
installed and no network. Its tools:
  echo     -> its text back, as is
  lookup   -> text plus structured content that holds an id of its own
  fail     -> a JSON-RPC error; sad -> a result marked isError
  shot     -> a 300 KB picture and a line of text; photo -> the picture alone
  ask      -> pings the client under the request's own number, answers once ponged
  slow     -> answers after "seconds", unless told the call was cancelled
  chatty   -> notices for "seconds", more than a thousand of them, then the answer
  big      -> one answer of "mb" megabytes
  db.query -> a name a model API refuses, and one 80 characters long
  paged    -> on the second page of the list
  peek     -> marked read-only
Every message it gets goes to $FAKE_MCP_LOG, with BADLINE before one that is not
JSON by itself. $FAKE_MCP_START holds its first answer back that many seconds."""
import base64, json, os, sys, threading, time

log = open(os.environ.get("FAKE_MCP_LOG", "/dev/null"), "a")
out_lock, gone, pongs = threading.Lock(), {}, {}

def note(s):
    log.write(s + "\n"); log.flush()

def send(o):
    with out_lock:
        sys.stdout.write(json.dumps(o, separators=(",", ":")) + "\n"); sys.stdout.flush()

def answer(mid, result):                       # the TypeScript SDK's order
    send({"result": result, "jsonrpc": "2.0", "id": mid})

def text(s, **more):
    return dict({"content": [{"type": "text", "text": s}]}, **more)

LONG = "a_tool_whose_name_goes_on_well_past_the_sixty_four_characters_a_model_api_takes"
def tool(name, desc, props=None, **more):
    return dict({"name": name, "description": desc,
                 "inputSchema": {"type": "object", "properties": props or {}}}, **more)
TOOLS = [
    tool("echo", 'Says it back.\nA second line, with a "quoted" word', {"text": {"type": "string"}, "id": {"type": "number", "default": 5}}),
    tool("lookup", "One record by its number", {"id": {"type": "number"}}),
    tool("fail", "Always refused"), tool("sad", "Always fails"),
    tool("shot", "A picture and a line"), tool("photo", "A picture"),
    tool("ask", "Pings first"), tool("slow", "Takes its time", {"seconds": {"type": "number"}}),
    tool("chatty", "Talks while it works", {"seconds": {"type": "number"}}),
    tool("big", "A long answer", {"mb": {"type": "number"}}),
    tool("db.query", "A dotted name"), tool(LONG, "A long name"),
    tool("peek", "Only looks", annotations={"readOnlyHint": True}),
]
PIC = base64.b64encode(b"\x89PNG\r\n\x1a\n" + b"\0" * 225000).decode()

def call(mid, name, a):
    if name == "echo": answer(mid, text(a.get("text", "")))
    elif name == "lookup": answer(mid, text("record seven", structuredContent={"id": 990007, "title": "seven"}))
    elif name == "fail": send({"jsonrpc": "2.0", "id": mid, "error": {"code": -32602, "message": "no such issue: 41"}})
    elif name == "sad": answer(mid, text("the disk is full", isError=True))
    elif name == "shot": answer(mid, {"content": [{"type": "image", "data": PIC, "mimeType": "image/png"}, {"type": "text", "text": "the page is blue"}]})
    elif name == "photo": answer(mid, {"content": [{"type": "image", "data": PIC, "mimeType": "image/png"}]})
    elif name == "ask":
        ev = pongs[mid] = threading.Event()
        send({"jsonrpc": "2.0", "id": mid, "method": "ping"})
        answer(mid, text("ponged" if ev.wait(5) else "never ponged"))
    elif name == "slow":
        ev = gone[mid] = threading.Event()
        if not ev.wait(float(a.get("seconds", 1))): answer(mid, text("slept well"))
    elif name == "chatty":
        end, i = time.time() + float(a.get("seconds", 1)), 0
        while time.time() < end or i < 1500:
            send({"jsonrpc": "2.0", "method": "notifications/message", "params": {"level": "info", "data": "step %d" % i}})
            i += 1
            time.sleep(0.0005)
        answer(mid, text("talked it through"))
    elif name == "big": answer(mid, text("x" * int(float(a.get("mb", 1)) * 1024 * 1024)))
    elif name in ("db.query", LONG, "paged", "peek"): answer(mid, text("this is " + name))
    else: send({"jsonrpc": "2.0", "id": mid, "error": {"code": -32602, "message": "Unknown tool: " + name}})

for line in sys.stdin:
    try: m = json.loads(line)
    except ValueError:
        note("BADLINE " + line.rstrip("\n")); continue
    note(json.dumps(m))
    method, mid = m.get("method"), m.get("id")
    if method == "initialize":
        time.sleep(float(os.environ.get("FAKE_MCP_START", "0")))
        answer(mid, {"protocolVersion": m["params"]["protocolVersion"], "capabilities": {"tools": {}}, "serverInfo": {"name": "fake", "version": "0"}})
    elif method == "tools/list":
        if (m.get("params") or {}).get("cursor") == "two": answer(mid, {"tools": [tool("paged", "On the second page")]})
        else: answer(mid, {"tools": TOOLS, "nextCursor": "two"})
    elif method == "tools/call":
        p = m.get("params") or {}
        threading.Thread(target=call, args=(mid, p.get("name"), p.get("arguments") or {}), daemon=True).start()
    elif method == "notifications/cancelled":
        ev = gone.get((m.get("params") or {}).get("requestId"))
        if ev: ev.set()
    elif method is None and mid in pongs: pongs[mid].set()

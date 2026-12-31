#!/usr/bin/env python3
"""A stand-in for the Anthropic Messages API, streaming SSE, for the pty harness.
Lets the CLOUD render path (the one Claude takes) be tested with no network and
no account. Usage: fakeanthropic.py PORT LOGFILE

Replies are chosen from the last user message, like fakehakm.py:
  "CLAUDETOOL" -> prose, then a text-dialect tool call (what Claude emitted in
                  the dogfood session), then prose on the follow-up turn
  "CLAUDESLOW" -> as CLAUDETOOL, each call 2.5 s late (the spinner shows the turn so far)
  "CLAUDEWRITE" -> a write_file call with a 4 KB body, then prose (the payload
                  that should not ride along in every later request)
  "CLAUDEGOESON" -> a tool call, then prose that invents its result (what Haiku
                  did); the request's stop_sequences cut it like the real API
  "CLAUDELONGCALL" -> as CLAUDETOOL, the call over a second in the writing
  "CLAUDEEXPIRED" -> 401 expired token; POST .../oauth/token refuses the refresh
  "CLAUDEFULL" -> 400 "prompt is too long" until the request carries a compaction
                  digest, then a normal answer
  "CLAUDEBUSY" -> 529 overloaded the first time it is asked, then a normal answer
  "CLAUDEDOWN" -> 529 every time; "CLAUDENOPE" -> 404, no such model
  anything else -> a multi-line answer, streamed in 3-character deltas, with a
                  delta that ends in a backslash on purpose
With tools in the request's own field (an API key):
  "NATIVELOOK" -> a thought, words, then a list_dir call whose arguments take a second
  "KEPTNOT" beside it -> the replies say nothing was kept of the prompt
  "NATIVECUT"  -> half an answer, then an error inside the stream
  "NATIVESTALL" -> the reply opens, and nothing comes for 3 s
  "NATIVEBUSY" -> an error inside the stream before the first word, once; then a normal answer
  "NATIVEWRITE" -> a thought, words, then a write_file call with a 4 KB body, then a look at the folder
A thought is signed with what stood before it, as the newest models do, and a request that
brings one back behind anything else is turned down (400, "bound to a different conversation").
  "NOKEEP" -> 400 for a request with cache_control on it, as a host that does not know the field
On a path that ends in /chat/completions it speaks the other wire, as a router does:
  "ROUTERBUSY" -> an error inside the stream before the first word, once; then an answer
  "ROUTERCUT"  -> half an answer, then an error inside the stream
A request that does not ask to stream gets its reply whole.
Each request body is appended to LOGFILE."""
import sys, json, time, hashlib
from http.server import BaseHTTPRequestHandler, HTTPServer

PORT, LOG = int(sys.argv[1]), sys.argv[2]

asked = {}
def first(last, word):
    """Is this the first request that ends with the word?"""
    if word not in last: return False
    asked[word] = asked.get(word, 0) + 1
    return asked[word] == 1

def bare(x):
    """A request's part without what the check leaves out: thoughts and cache marks."""
    if isinstance(x, list): return [bare(v) for v in x if not (isinstance(v, dict) and "thinking" in (v.get("type") or ""))]
    if isinstance(x, dict): return {k: bare(v) for k, v in x.items() if k != "cache_control"}
    return x

def signed(body, upto, thought):
    """The signature of a thought had after the first messages, the thought before it named in it."""
    was = [bare(body.get("system")), bare(body.get("tools")), bare(body["messages"][:upto]), thought]
    return "FAKEsig+/=" + hashlib.sha1(json.dumps(was, sort_keys=True).encode()).hexdigest()

def thoughts(body):
    """(the last thought's signature, what the API says if one came back behind something else)"""
    last = None
    for i, m in enumerate(body.get("messages", [])):
        for j, b in enumerate(m["content"] if isinstance(m["content"], list) else []):
            if b.get("type") != "thinking": continue
            if b["signature"] != signed(body, i, last):
                return last, ("messages.%d.content.%d: Invalid `signature` in `thinking` block. The block is bound to a different "
                              "conversation. Remove the block, or set `thinking.block_binding.prefix_mismatch_behavior` to \"drop_block\"." % (i, j))
            last = b["signature"]
    return last, None

def used(body):
    """Ten tokens went up. With the chat kept in its cache the API counts that part apart."""
    return dict({"input_tokens": 3, "cache_creation_input_tokens": 2, "cache_read_input_tokens": 5} if "cache_control" in body and "KEPTNOT" not in json.dumps(body["messages"][-3:])
                else {"input_tokens": 10}, output_tokens=0)

def chunks(s, n=3):
    return [s[i:i + n] for i in range(0, len(s), n)]

def reply_for(body):
    msgs = body.get("messages", [])
    last = msgs[-1] if msgs else {}
    c = last.get("content", "")
    if isinstance(c, list):
        c = " ".join(p.get("text", "") or json.dumps(p.get("content", "")) for p in c if isinstance(p, dict))
    if "observation" in c or "tool_result" in json.dumps(last):
        if "CLAUDESLOW" in json.dumps(msgs): time.sleep(2.5)       # the spinner has time to show the turn so far
        return "Found alpha.txt in the folder.\nThat is everything here."
    if "CLAUDEWRITE" in c:
        body = "x = 1\\n" * 680
        return 'Writing it now.\n<tool name="write_file">\n{"path": "big.py", "content": "%s"}\n</tool>' % body
    if "CLAUDERESTS" in c: return "A line that rests\0 and goes on to its end.\nThat was all of it."
    if "CLAUDEGOESON" in c:
        return ('<tool name="list_dir">\n{"path": "."}\n</tool>\n\n'
                "It looks like there's no project directory set up here.")
    if "CLAUDETOOL" in c or "CLAUDESLOW" in c or "CLAUDELONGCALL" in c:
        if "CLAUDESLOW" in c: time.sleep(2.5)                     # the first call too: the spinner shows it going out
        return ('Let me check what is in the project:\n<tool name="list_dir">\n{"path": "."%s}\n</tool>'
                % (" " * 400 if "CLAUDELONGCALL" in c else ""))
    return ("Here is a longer answer that wraps across more than one line of the terminal, "
            "so the rail has to carry on under it.\nSecond line: a path C:\\\\temp\\\\ and a "
            "backslash at a chunk edge.\n\n- one\n- two\n\nDone.")

class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_POST(self):
        n = int(self.headers.get("Content-Length", 0))
        raw = self.rfile.read(n)
        with open(LOG, "ab") as f: f.write(raw + b"\n")
        try: body = json.loads(raw)
        except Exception: body = {}
        def refuse(code, msg):
            self.send_response(code)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(msg)))
            self.end_headers()
            self.wfile.write(msg)
        if self.path.endswith("/oauth/token"):            # the sign-in server: this refresh token is over
            with open(LOG + ".refresh", "a") as f: f.write("refresh\n")
            return refuse(400, b'{"error":"invalid_grant","error_description":"Refresh token expired"}')
        if "CLAUDEEXPIRED" in json.dumps(body.get("messages", [])):
            return refuse(401, b'{"type":"error","error":{"type":"authentication_error","message":"OAuth access token has expired."}}')
        if "CLAUDEFULL" in json.dumps(body.get("messages", [])) and "compacted" not in json.dumps(body.get("messages", [])):
            msg = b'{"type":"error","error":{"type":"invalid_request_error","message":"prompt is too long: 210000 tokens > 200000 maximum"}}'
            self.send_response(400)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(msg)))
            self.end_headers()
            self.wfile.write(msg)
            return
        last = json.dumps(body.get("messages", [])[-1:])
        if self.path.endswith("/chat/completions"): return self.router(last)
        body["last_thought"], wrong = thoughts(body)
        if not wrong and "NOKEEP" in last and "cache_control" in body: wrong = "cache_control: Extra inputs are not permitted"
        if wrong: return refuse(400, json.dumps({"type": "error", "error": {"type": "invalid_request_error", "message": wrong}}).encode())
        if first(last, "CLAUDEBUSY") or "CLAUDEDOWN" in last:
            return refuse(529, b'{"type":"error","error":{"type":"overloaded_error","message":"Overloaded"}}')
        if "CLAUDENOPE" in last:
            return refuse(404, b'{"type":"error","error":{"type":"not_found_error","message":"model: claude-nope"}}')
        if not body.get("stream"):
            return self.whole(b'{"type":"message","role":"assistant","content":[{"type":"text","text":"All of it at once."}],'
                              b'"stop_reason":"end_turn","usage":{"input_tokens":10,"output_tokens":20}}')
        if "tool_result" in last and "toolu_2" in last: return self.native("", body)     # it wrote, now it looks
        if body.get("tools") and "NATIVE" in last and "tool_result" not in last and (first(last, "NATIVEBUSY") or "NATIVEBUSY" not in last):
            return self.native(last, body)
        text = reply_for(body)
        stop_reason = "end_turn"
        for sq in body.get("stop_sequences") or []:      # as the API does: cut, and drop the sequence
            k = text.find(sq)
            if k >= 0: text, stop_reason = text[:k], "stop_sequence"
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.end_headers()
        def ev(obj):
            self.wfile.write(("event: %s\ndata: %s\n\n" % (obj["type"], json.dumps(obj))).encode())
            self.wfile.flush()
        ev({"type": "message_start", "message": {"id": "m1", "role": "assistant", "content": [], "usage": used(body)}})
        ev({"type": "content_block_start", "index": 0, "content_block": {"type": "text", "text": ""}})
        for i, part in enumerate(text.split("\0")):
            if i: time.sleep(1.5)                                 # a line stands half written
            for c in chunks(part):
                ev({"type": "content_block_delta", "index": 0, "delta": {"type": "text_delta", "text": c}})
                time.sleep(0.01)
        ev({"type": "content_block_stop", "index": 0})
        ev({"type": "message_delta", "delta": {"stop_reason": stop_reason}, "usage": {"output_tokens": 20}})
        ev({"type": "message_stop"})

    def whole(self, msg):
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.end_headers()
        self.wfile.write(msg)
    def router(self, last):
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.end_headers()
        def ev(**o):
            self.wfile.write(("data: %s\n\n" % json.dumps(o)).encode()); self.wfile.flush()
        said = lambda s, why=None: {"index": 0, "delta": {"content": s}, "finish_reason": why}
        broke = {"code": 502, "message": "Provider disconnected"}
        if first(last, "ROUTERBUSY"): return ev(id="g1", error=broke, choices=[said("", "error")])
        for c in chunks("Half an answer, "): ev(id="g1", choices=[said(c)])
        if "ROUTERCUT" in last: return ev(id="g1", error=broke, choices=[said("", "error")])
        ev(id="g1", choices=[said("and the other half.")]); ev(id="g1", choices=[said("", "stop")])
        self.wfile.write(b"data: [DONE]\n\n")
    def native(self, last, body):
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.end_headers()
        def ev(kind, **o):
            self.wfile.write(("event: %s\ndata: %s\n\n" % (kind, json.dumps(dict(type=kind, **o)))).encode())
            self.wfile.flush()
        def block(i, b, deltas=(), wait=0.0):
            ev("content_block_start", index=i, content_block=b)
            for d in deltas: ev("content_block_delta", index=i, delta=d); time.sleep(wait)
            ev("content_block_stop", index=i)
        words = lambda s: [{"type": "text_delta", "text": c} for c in chunks(s)]
        try:
            ev("message_start", message={"id": "m1", "role": "assistant", "content": [], "stop_reason": None, "usage": used(body)})
            ev("ping")
            if "NATIVEBUSY" in last: return ev("error", error={"type": "overloaded_error", "message": "Overloaded"})
            if "NATIVESTALL" in last: time.sleep(3); return
            if "NATIVECUT" in last:
                ev("content_block_start", index=0, content_block={"type": "text", "text": ""})
                for d in words("Half an answer, "): ev("content_block_delta", index=0, delta=d)
                return ev("error", error={"type": "overloaded_error", "message": "Overloaded"})
            block(0, {"type": "thinking", "thinking": "", "signature": ""},
                  [{"type": "thinking_delta", "thinking": 'they said "look"'}, {"type": "signature_delta", "signature": signed(body, len(body["messages"]), body["last_thought"])}])
            if "NATIVEWRITE" in last:
                block(1, {"type": "text", "text": ""}, words("I write it down."), 0.01)
                block(2, {"type": "tool_use", "id": "toolu_2", "name": "write_file", "input": {}},
                      [{"type": "input_json_delta", "partial_json": p} for p in ('{"path": "long.py", "content": "', "x = 1\\n" * 680, '"}')])
            else:
                block(1, {"type": "text", "text": ""}, words("I look at the folder first."), 0.01)
                block(2, {"type": "tool_use", "id": "toolu_1", "name": "list_dir", "input": {}},
                      [{"type": "input_json_delta", "partial_json": p} for p in ("", '{"pa', 'th": ', '"."', " ", " ", " ", " ", "}")], 0.15)
            ev("message_delta", delta={"stop_reason": "tool_use", "stop_sequence": None}, usage={"output_tokens": 20})
            ev("message_stop")
        except OSError: pass                                      # hako hung up

HTTPServer(("127.0.0.1", PORT), H).serve_forever()

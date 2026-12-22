#!/usr/bin/env python3
"""Like fakehakm.py but thinks for HAKO_FAKE_DELAY seconds (default 8) before
the first token — the long-turn case, where the spinner runs and the user is
still expected to be able to type, ctrl+o, or :q.

HAKO_FAKE_STOP=1 makes it the v0.0.11 engine: SIGUSR1 stops the reply (R with
what it has, here nothing), the process lives on, and the flag clears when the
next header arrives. Without it SIGUSR1 kills it, as it does an older engine.
With HAKO_FAKE_STOP each start appends "spawn <pid>" to $FAKE_LOG."""
import sys, os, time, signal
if "--version" in sys.argv[1:]:                # how hakm says its frame wire (FAKE_WIRE=none: an engine from before)
    w = os.environ.get("FAKE_WIRE", "1")
    print("hakm v0.0.0-fake%s (build fake)" % ("" if w == "none" else " wire " + w))
    sys.exit(0)
if "--info" in sys.argv[1:]:                   # what the weights' template wants: nothing to say, as before v0.0.15
    sys.exit(0)
inp, out = sys.stdin.buffer, sys.stdout.buffer
delay = float(os.environ.get("HAKO_FAKE_DELAY", "8"))
stoppable = os.environ.get("HAKO_FAKE_STOP") == "1"
stop = False
if stoppable:
    def on_stop(_sig, _frm):
        global stop
        stop = True
    signal.signal(signal.SIGUSR1, on_stop)
    if os.environ.get("FAKE_LOG"):
        open(os.environ["FAKE_LOG"], "a").write(f"spawn {os.getpid()}\n")
while True:
    hdr = inp.readline()
    if not hdr: break
    stop = False
    n, _ntok, _mt, stream = hdr.split()
    for _ in range(int(n)):
        inp.readline(); ln = int(inp.readline().decode().strip()); inp.read(ln)
    end = time.time() + delay
    while time.time() < end and not stop: time.sleep(0.02)
    if stop:
        out.write(b"R 0\n"); out.flush(); continue
    rep = "Took a while. Here it is."
    if int(stream):
        for i in range(0, len(rep), 3):
            b = rep[i:i+3].encode()
            out.write(f"T {len(b)}\n".encode() + b); out.flush(); time.sleep(0.05)
    b = rep.encode()
    out.write(f"R {len(b)}\n".encode() + b); out.flush()

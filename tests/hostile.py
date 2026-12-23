#!/usr/bin/env python3
"""Runs the snow against a Hyprland that lies: hostile.py SNOW OUTPUT

Each case answers its questions in a way no real one would. The snow has to stay
up, stay small and leave when told. OUTPUT is best a headless one:
hyprctl output create headless TEST
"""
import json, os, socket, subprocess, sys, tempfile, threading, time

snow, output = os.path.realpath(sys.argv[1]), sys.argv[2]
SECONDS = 5
MOST = int(os.environ.get("MOST_MB", 60))  # over what an ordinary run takes, which is mostly the graphics driver
real = os.environ["XDG_RUNTIME_DIR"]
display = os.path.join(real, os.environ["WAYLAND_DISPLAY"])


def window(i, x=20, y=100, w=600, h=300, **more):
    return {"address": hex(0x1000 + i * 16), "mapped": True, "hidden": False, "at": [x, y], "size": [w, h], "workspace": {"name": "1"},
            "floating": True, "monitor": 0, "class": "a", "tags": ["omarchy-titlebar"], "pinned": False, "fullscreen": 0, **more}


MONITOR = {"id": 0, "name": output, "x": 0, "y": 0, "scale": 1, "reserved": [0, 30, 0, 0], "activeWorkspace": {"name": "1"}, "specialWorkspace": {"name": ""}}
GOOD = {"j/monitors": [MONITOR], "j/clients": [window(1)], "cursorpos": "300, 99", "j/animations": [[]], "j/getoption": {"int": 30}}
dumps = lambda v: (v if isinstance(v, str) else json.dumps(v)).encode()


def endless(c):
    block = b"[" + b"0," * 32768
    for _ in range(3000): c.sendall(block)


def trickle(c):
    while True: c.sendall(b" "); time.sleep(0.05)


tick = [0]
def resizing(c):
    tick[0] += 1
    c.sendall(dumps([window(i, w=100 + (tick[0] * 7919 + i * 131) % 9000) for i in range(64)]))


CASES = {
    "ordinary": {},
    "endless reply": {"j/clients": endless},
    "trickling reply": {"j/clients": trickle},
    "no reply": {"j/clients": lambda c: time.sleep(9)},
    "huge windows": {"j/clients": [window(i, w=2_000_000_000, h=2_000_000_000) for i in range(64)]},
    "windows without end": {"j/clients": "[" + ",".join(json.dumps(window(i, w=1e300, x=-1e300)) for i in range(64)) + "]"},
    "windows not a number": {"j/clients": json.dumps([window(i, w=float("nan"), x=float("inf")) for i in range(9)])},
    "thousands of windows": {"j/clients": [window(i, w=3000) for i in range(2500)]},
    "always resizing": {"j/clients": resizing},
    "wrong kinds": {"j/clients": [None, 3, "x", [], {}, {"at": 3, "size": "x", "tags": {}, "class": 4, "address": None, "workspace": []}], "j/animations": {"a": 1}, "j/getoption": []},
    "nameless monitor": {"j/monitors": [{"name": None}, 4, {"name": output, "scale": 1e9, "reserved": "x"}]},
    "deep nesting": {"j/clients": "[" * 400000},
    "far pointer": {"cursorpos": lambda c: c.sendall(b"2000000000, 99" if int(time.time() * 20) % 2 else b"300, 99")},
}


def serve(path, answers):
    s = socket.socket(socket.AF_UNIX)
    s.bind(path); s.listen(64)

    def one(c):
        try:
            question = c.recv(200).decode()
            answer = next((v for k, v in answers.items() if question.startswith(k)), "")
            answer(c) if callable(answer) else c.sendall(dumps(answer))
        except OSError: pass
        finally: c.close()

    def loop():
        while True: threading.Thread(target=one, args=(s.accept()[0],), daemon=True).start()
    threading.Thread(target=loop, daemon=True).start()


def flood(path):
    s = socket.socket(socket.AF_UNIX)
    s.bind(path); s.listen(4)

    def loop():
        c = s.accept()[0]
        try:
            while True: c.sendall(b"openwindow>>" + b"x" * 9000 + b"\n"); time.sleep(0.02)
        except OSError: pass
    threading.Thread(target=loop, daemon=True).start()


def run(name, changes, results):
    with tempfile.TemporaryDirectory() as home:
        os.makedirs(home + "/hypr/x")
        serve(home + "/hypr/x/.socket.sock", {**GOOD, **changes})
        flood(home + "/hypr/x/.socket2.sock")
        env = {**os.environ, "XDG_RUNTIME_DIR": home, "WAYLAND_DISPLAY": display, "HYPRLAND_INSTANCE_SIGNATURE": "x",
               # Compiled shaders come out of a cache or not, which is 50 MB apart.
               "__GL_SHADER_DISK_CACHE": "0", "MESA_SHADER_CACHE_DISABLE": "true"}
        p = subprocess.Popen([snow, output], stdin=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
        heap, end = 0, time.time() + SECONDS
        while time.time() < end and p.poll() is None:
            try: heap = max(heap, next(int(l.split()[1]) for l in open(f"/proc/{p.pid}/status") if l.startswith("RssAnon")))
            except (OSError, StopIteration): pass
            time.sleep(0.02)
        up = p.poll() is None
        try: p.stdin.close(); code = p.wait(3)
        except subprocess.TimeoutExpired: p.kill(); code = "stuck"
        said = p.stderr.read().decode(errors="replace").strip().splitlines()
        wrong = [] if up else ["stopped"]
        if code != 0: wrong.append(f"left with {code}")
        results[name] = (heap // 1024, wrong, said[:3])


results = {}
threads = [threading.Thread(target=run, args=(n, c, results)) for n, c in CASES.items()]
for t in threads: t.start()
for t in threads: t.join()
for name in CASES:
    heap, wrong, said = results[name]
    if heap > results["ordinary"][0] + MOST: wrong.append("too much memory")
    print(f"{'FAIL' if wrong else 'ok':5}{name:22}{heap:5} MB  {', '.join(wrong)} {' | '.join(said) if wrong else ''}"[:230])
sys.exit(any(wrong for _, wrong, _ in results.values()))

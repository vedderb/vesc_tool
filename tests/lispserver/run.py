#!/usr/bin/env python3
# Plays an editor for the language server of LispBM, and tries the options --lispCheck, --lispDoc and --lispRun.
# Usage: run.py <path to vesc_tool> [folder]...
# What the server shows for all scripts in the folders, such as documentation/examples/lispbm, is compared with --lispCheck and
# --lispAiCheck, as they are and with a mistake in each. It uses a home folder of its own, so the settings of the user are
# not read or changed.

import json, os, queue, random, re, shutil, socket, subprocess, sys, tempfile, threading, time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

TOOL = os.path.abspath(sys.argv[1])
home = tempfile.TemporaryDirectory()
HOME = Path(home.name)
env = {k: v for k, v in os.environ.items() if k not in ("DISPLAY", "WAYLAND_DISPLAY", "QT_QPA_PLATFORM")}
env.update(HOME=str(HOME), XDG_CONFIG_HOME=str(HOME / "config"), XDG_DATA_HOME=str(HOME / "data"), XDG_CACHE_HOME=str(HOME / "cache"))
# A build with no_llm does not have --lispAiCheck
HAS_ASSISTANT = "--lispAiCheck" in subprocess.run([TOOL, "--help"], capture_output=True, text=True, env=env).stderr
failed = 0


def ok(name, good, what=""):
    global failed
    failed += not good
    if not good:
        print("FAIL", name, what)
    else:
        print("ok  ", name)


class Client:
    """An editor. Everything that comes has to be a message of the protocol."""

    def __init__(self, port=0):
        self.proc = self.sock = None
        if port:
            self.sock = socket.create_connection(("127.0.0.1", port), 5)
            self.input = self.sock.makefile("rb")
        else:
            self.proc = subprocess.Popen([TOOL, "--lispServer", "--stdio"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                         stderr=subprocess.DEVNULL, env=env)
            self.input = self.proc.stdout
        self.id = 0
        self.messages = queue.Queue()
        self.shown = {}
        self.versions = {}
        self.garbage = b""
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        while line := self.input.readline():
            m = re.fullmatch(rb"Content-Length: (\d+)\r\n", line)
            if not m or self.input.readline() != b"\r\n":
                self.garbage += line
                break
            self.messages.put(json.loads(self.input.read(int(m[1]))))
        self.messages.put(None)

    def write(self, data):
        if self.sock:
            self.sock.sendall(data)
        else:
            self.proc.stdin.write(data)
            self.proc.stdin.flush()

    def send(self, message, split=False):
        data = json.dumps({"jsonrpc": "2.0", **message}).encode()
        data = b"Content-Length: %d\r\n\r\n" % len(data) + data
        for part in [data[i:i + 1] for i in range(len(data))] if split else [data]:
            self.write(part)

    def notify(self, method, **params):
        self.send({"method": method, "params": params})

    def next(self, timeout=30):
        m = self.messages.get(timeout=timeout)
        if m and m.get("method") == "textDocument/publishDiagnostics":
            self.shown[m["params"]["uri"]] = m["params"]["diagnostics"]
            self.versions[m["params"]["uri"]] = m["params"].get("version")
        return m

    def ask(self, method, split=False, **params):
        self.id += 1
        self.send({"id": self.id, "method": method, "params": params}, split)
        while m := self.next():
            if m.get("id") == self.id:
                return m
        raise EOFError("The server ended")

    def start(self, **options):
        return self.ask("initialize", processId=None, rootUri=None, capabilities={}, initializationOptions=options)

    def settle(self, changed=True):
        """Until everything that was sent is checked. The server waits for 300 ms after a change, but not after opening
        a file. It checks one file between two answers, so this does not depend on how busy the computer is."""
        for wait in [changed * 0.35] + [0] * 6:
            self.ask("textDocument/hover", textDocument={"uri": "none:"}, position={"line": 0, "character": 0})
            time.sleep(wait)

    def open(self, path, text=None):
        self.notify("textDocument/didOpen", textDocument={"uri": uri(path), "languageId": "lisp", "version": 1,
                                                          "text": path.read_text() if text is None else text})

    def change(self, path, text, version=2):
        self.notify("textDocument/didChange", textDocument={"uri": uri(path), "version": version}, contentChanges=[{"text": text}])

    def at(self, method, path, text, place, after=0):
        """Asks about the first place in the text, or a number of characters after the start of it."""
        pos = text.index(place) + after
        before = text[:pos]
        position = {"line": before.count("\n"), "character": units(before.rsplit("\n", 1)[-1])}
        return self.ask("textDocument/" + method, textDocument={"uri": uri(path)}, position=position)["result"]

    def problems(self, path):
        return [(d["range"]["start"]["line"] + 1, d["severity"], d["message"], d.get("code")) for d in self.shown.get(uri(path), [])]

    def end(self):
        self.ask("shutdown")
        self.send({"method": "exit"})
        return self.proc.wait(10) if self.proc else None


def uri(path):
    return Path(path).as_uri()


def units(text):  # As the protocol counts characters
    return len(text.encode("utf-16-le")) // 2


def marked(text, d):
    """What a message is shown at."""
    line = text.split("\n")[d["range"]["start"]["line"]].encode("utf-16-le")
    return line[2 * d["range"]["start"]["character"]:2 * d["range"]["end"]["character"]].decode("utf-16-le")


def tool(*args):
    r = subprocess.run([TOOL, *map(str, args)], capture_output=True, text=True, env=env, timeout=120, cwd=HOME)
    return r.returncode, r.stdout


MAIN = """; @hw Express
(import "lib/lib.lisp" 'lib)
(read-eval-program lib)
; The speed that is shown
; in km/h
(defun show-speed (scale) {
    (var speed (* (canget-rpm 10) scale))
    (print (twice speed))
    speed
})

(show-speed 3.6)
(set-curent 10)
(print "åäö 😀") (twice)
"""
LIB = """; Two times x
(defun twice (x) (* x 2))
(define unused 3)
"""


def program():
    folder = HOME / "program"
    (folder / "lib").mkdir(parents=True, exist_ok=True)
    (folder / "main.lisp").write_text(MAIN)
    (folder / "lib" / "lib.lisp").write_text(LIB)
    return folder / "main.lisp", folder / "lib" / "lib.lisp"


def basics(c, name):
    """What an editor does, over stdin and stdout or a port."""
    main, lib = program()
    r = c.ask("textDocument/hover", textDocument={"uri": uri(main)}, position={"line": 0, "character": 0})
    ok(name + "initialize comes first", r.get("error", {}).get("code") == -32002, r)
    r = c.start()["result"]
    ok(name + "initialize", r["capabilities"]["hoverProvider"] and r["serverInfo"]["name"] == "VESC Tool", r)
    c.notify("initialized")

    c.open(main)
    c.settle()
    p = c.problems(main)
    ok(name + "a name that is misspelled", any(l == 13 and s == 1 and "set-curent" in m for l, s, m, _ in p), p)
    ok(name + "arguments that are missing in a function of another file", any(l == 14 and "twice" in m for l, _, m, _ in p), p)
    ok(name + "nothing else", len(p) == 2, p)
    ok(name + "what is marked", [marked(MAIN, d) for d in c.shown[uri(main)]] == ["set-curent", "twice"], c.shown)
    ok(name + "the version", c.versions[uri(main)] == 1, c.versions)

    fixed = MAIN.replace("set-curent 10", "print 10").replace("(twice)", "(twice 1)")
    c.change(main, fixed)
    c.settle()
    ok(name + "a change that is not saved", c.problems(main) == [] and c.versions[uri(main)] == 2, c.shown)

    # The other file is changed too, and not saved
    c.open(lib)
    c.settle()
    lib2 = "\n\n" + LIB.replace("twice (x)", "twice (x y)")
    c.change(lib, lib2)
    c.settle()
    p = c.problems(main)
    ok(name + "a change in an open file of the program", len(p) == 1 and p[0][0] == 8 and "defined with 2" in p[0][2], p)
    r = c.at("definition", main, fixed, "(twice speed", 3)
    ok(name + "definition in an open file", r == {"uri": uri(lib), "range": {"start": {"line": 3, "character": 7}, "end": {"line": 3, "character": 12}}}, r)
    c.notify("textDocument/didClose", textDocument={"uri": uri(lib)})
    c.settle()
    ok(name + "the file on the disk counts after it is closed", c.problems(main) == [], c.shown)
    r = c.at("definition", main, fixed, "(twice speed", 3)
    ok(name + "definition in a file that is not open", r and r["uri"] == uri(lib) and r["range"]["start"] == {"line": 1, "character": 7}, r)
    r = c.at("definition", main, fixed, "(show-speed 3.6", 12 - 1)
    ok(name + "definition in the same file", r and r["uri"] == uri(main) and r["range"]["start"] == {"line": 5, "character": 7}, r)
    r = c.at("definition", main, fixed, "    speed\n", 6)
    ok(name + "definition of a local", r and r["range"]["start"] == {"line": 6, "character": 9}, r)
    ok(name + "no definition", c.at("definition", main, fixed, "canget-rpm", 2) is None)

    r = c.at("hover", main, fixed, "canget-rpm", 2)
    ok(name + "hover", r and "### canget-rpm" in r["contents"]["value"] and r["contents"]["kind"] == "markdown", r)
    ok(name + "hover marks the symbol", r and r["range"] == {"start": {"line": 6, "character": 19}, "end": {"line": 6, "character": 29}}, r)
    r = c.at("hover", main, fixed, "(twice speed", 3)
    ok(name + "hover for a function of the program", r and "Two times x" in r["contents"]["value"] and "lib.lisp, line 2" in r["contents"]["value"], r)
    ok(name + "hover on nothing", c.at("hover", main, fixed, "\n\n", 1) is None)

    typed = fixed + "(show-s)"
    c.change(main, typed, 3)
    r = c.at("completion", main, typed, "(show-s)", 7)
    items = {i["label"]: i for i in r}
    ok(name + "completion", {"show-speed", "twice", "print", "canget-rpm"} <= set(items), sorted(items)[:20])
    ok(name + "completion has each name once", len(items) == len(r), len(r))
    ok(name + "completion replaces the symbol", items["show-speed"]["textEdit"] ==
       {"newText": "show-speed", "range": {"start": {"line": 14, "character": 1}, "end": {"line": 14, "character": 7}}}, items["show-speed"])
    ok(name + "completion has only symbols", not re.search(r"[(){}\[\],\s]", "".join(items)), sorted(items)[:20])
    ok(name + "completion documents the program", "The speed that is shown" in items["show-speed"]["documentation"]["value"], items["show-speed"])
    ok(name + "completion leaves out the other platform", "canget-rpm" in items and "foc-openloop" not in items)
    ok(name + "completion leaves out locals of other functions", "speed" not in items)
    r = c.ask("completionItem/resolve", **items["canget-rpm"])["result"]
    ok(name + "completion documents a function", "canget-rpm" in r["documentation"]["value"] and r["detail"].startswith("(canget-rpm"), r)
    r = c.at("completion", main, typed, "    speed\n", 4)
    ok(name + "completion of a local", "speed" in [i["label"] for i in r])
    ok(name + "no completion in a comment", c.at("completion", main, typed, "speed that", 3) is None)
    ok(name + "no completion in a string", c.at("completion", main, typed, "lib/lib", 2) is None)

    r = c.ask("textDocument/rename")
    ok(name + "a method that it does not have", r.get("error", {}).get("code") == -32601, r)


def details():
    main, lib = program()
    c = Client()
    ok("parts of messages", "result" in c.ask("initialize", split=True, capabilities={}))
    c.write(b"content-type: x\r\nCONTENT-LENGTH: 3\r\n\r\n{x}")
    ok("what is not JSON", c.next()["error"]["code"] == -32700)

    text = '(defun f (x) {\n    (print "😀å") (eval x)\n})\n;; no-compile\n(defun g (x) (eval x))\n(f 1) (g 1)\n'
    a = HOME / "bytecode.lisp"
    c.open(a, text)
    c.settle()
    p = c.problems(a)
    ok("bytecode", len(p) == 1 and p[0][1] == 2 and p[0][3] == "bytecode" and "f is not compiled to bytecode: uses eval" in p[0][2], p)
    ok("the place after other characters", [marked(text, d) for d in c.shown[uri(a)]] == ["eval"], c.shown)
    c.change(a, ";; no-compile-file\n" + text)
    c.settle()
    ok("no-compile-file", c.problems(a) == [], c.shown)

    c.change(a, "(print 1)\r\n(print (+ 1 2)\r\n", 3)
    c.settle()
    p = c.problems(a)
    ok("a bracket that is missing, with \\r\\n", len(p) == 1 and p[0][:2] == (2, 1), p)
    c.change(a, '(print "åäö" (foo-baar 1))\n(defun foo-bar (x) x)\n', 4)
    c.settle()
    ok("a function of the file that is misspelled", ["foo-bar" in m for _, _, m, _ in c.problems(a)] == [True], c.problems(a))
    c.change(a, "", 5)
    c.settle()
    ok("an empty file", c.problems(a) == [], c.problems(a))
    r = c.ask("textDocument/completion", textDocument={"uri": uri(a)}, position={"line": 5, "character": 7})
    ok("a place after the end", len(r["result"]) > 500)
    c.notify("textDocument/didOpen", textDocument={"uri": "untitled:Untitled-1", "languageId": "lisp", "version": 1, "text": "(prnt 1)"})
    c.settle()
    ok("text that is not a file", len(c.shown.get("untitled:Untitled-1", [])) == 1, c.shown)
    ok("a file that is not open", c.at("hover", HOME / "other.lisp", "x", "x") is None)
    space = HOME / "with space å.lisp"
    space.write_text("(prnt 1)")
    c.open(space)
    c.settle()
    ok("a space in the name", len(c.problems(space)) == 1, c.shown)
    c.notify("textDocument/didClose", textDocument={"uri": uri(space)})
    c.settle()
    ok("nothing is shown for a closed file", c.shown[uri(space)] == [])
    ok("the end", c.end() == 0 and not c.garbage, c.garbage)

    # What the editor can choose, and what the code says goes first
    escOnly = "(foc-openloop 5 1000)\n"
    for options, code, num, name in (({}, escOnly, 0, "no platform"), ({"platform": "Express"}, escOnly, 1, "platform"),
                                     ({"platform": "Express"}, "; @hw ESC\n" + escOnly, 0, "platform of the code"),
                                     ({"platform": "ESC", "firmware": "5.03"}, escOnly, 1, "firmware"),
                                     ({"bytecode": False}, "(defun f (x) (eval x))\n(f 1)\n", 0, "no bytecode")):
        c = Client()
        c.start(**options)
        c.open(a, code)
        c.settle()
        ok("option: " + name, len(c.problems(a)) == num, c.problems(a))
        c.end()

    # The hardware that a comment names, for a motor controller and for VESC Express
    hw = HOME / "hw"
    (hw / "conf").mkdir(parents=True, exist_ok=True)
    (hw / "conf" / "hw_esc.c").write_text('#include "mc_interface.h"\nvoid f(void) {\n\tlbm_add_extension("lamp-set", ext_lamp);\n}\n')
    (hw / "conf" / "hw_express.c").write_text('#include "driver/gpio.h"\n#include "hw_common.c"\n')
    (hw / "conf" / "hw_common.c").write_text('void f(void) {\n\tlbm_add_extension("lamp-set", ext_lamp);\n}\n')
    for conf, wrong in (("hw_esc.c", "wifi-scan-networks"), ("hw_express.c", "foc-openloop")):
        text = "; @hw conf/%s\n(lamp-set 1)\n(lamp-sat 1)\n(%s 1 2)\n(lamp-set 2)\n" % (conf, wrong)
        c = Client()
        c.start(platform="ESC")
        c.open(hw / "main.lisp", text)
        c.settle()
        p = c.problems(hw / "main.lisp")
        ok(conf + ": what is wrong", [l for l, _, _, _ in p] == [3, 4] and "Did you mean `lamp-set`" in p[0][2] and "only available" in p[1][2], p)
        r = c.at("hover", hw / "main.lisp", text, "lamp-set", 2)
        ok(conf + ": hover", r and "of the hardware" in r["contents"]["value"], r)
        r = [i for i in c.at("completion", hw / "main.lisp", text, "lamp-sat", 6) if i["label"] == "lamp-set"]
        ok(conf + ": completion", len(r) == 1 and r[0]["kind"] == 3, r)
        c.end()
        (hw / "main.lisp").write_text(text)
        code, out = tool("--lispCheck", hw / "main.lisp")
        ok(conf + ": --lispCheck", code == 1 and "2 errors, 0 warnings" in out, out)

    c = Client()
    c.start()
    c.send({"method": "exit"})
    ok("exit without shutdown", c.proc.wait(10) == 1)
    c = Client()
    c.start()
    c.proc.stdin.close()
    ok("the editor is gone", c.proc.wait(10) == 1)
    c = Client()
    c.write(b"POST / HTTP/1.1\r\nContent-Length: 2\r\n\r\n{}")
    ok("another protocol", c.proc.wait(10) == 1 and c.messages.get(timeout=5) is None and not c.garbage)


def options():
    main, lib = program()
    code, out = tool("--lispCheck", main)
    ok("--lispCheck", code == 1 and "program/main.lisp:13: error: " in out and "program/main.lisp:14: " in out and
       out.endswith("\nChecked 2 files: 2 errors, 0 warnings, 0 functions not compiled to bytecode\n"), out)
    code, out2 = tool("--lispCheck", lib)
    ok("--lispCheck from another file of the program", code == 1 and sorted(out.split("\n")) == sorted(out2.split("\n")), out2)
    main.write_text("(foc-openloop 5 1000)\n(defun f (x) (eval x))\n(f 1)\n")
    code, out = tool("--lispCheck", main)
    ok("--lispCheck without errors", code == 0 and "main.lisp:2: bytecode: f is not compiled to bytecode: uses eval" in out, out)
    main.write_text("(defun foo-a () 1)\n(defun foo-b () 1)\n(defun foo-d () 1)\n(foo-c)\n")
    ok("--lispCheck suggests the same name each time", {"`foo-a`?" in tool("--lispCheck", main)[1] for _ in range(6)} == {True})
    main.write_text("(foc-openloop 5 1000)\n")
    code, out = tool("--lispCheck", str(main) + ":Express")
    ok("--lispCheck for a platform", code == 1 and "main.lisp:1: error: " in out, out)
    ok("--lispCheck for a firmware", tool("--lispCheck", str(main) + ":ESC:5.03")[0] == 1 and tool("--lispCheck", str(main) + "::5.03")[0] == 1)
    main.write_text('(import "missing.lisp" \'x)\n(foo-one 1)\n(foo-two 1)\n')
    code, out = tool("--lispCheck", main)
    ok("--lispCheck names what is not known", "note: " in out and "foo-one, foo-two" in out, out)
    ok("--lispCheck without a file", tool("--lispCheck", HOME / "no.lisp")[0] == 1)

    code, out = tool("--lispDoc", "get-adc set-current")
    ok("--lispDoc", code == 0 and "### get-adc" in out and "### set-current" in out, out[:300])
    code, out = tool("--lispDoc", "set-curent")
    ok("--lispDoc for a name that does not exist", code == 1 and "does not exist" in out and "set-current" in out and out.count("\n") == 1, out)
    code, out = tool("--lispDoc", "when")
    ok("--lispDoc for a name from another Lisp", code == 1 and "(if cond" in out, out)
    ok("--lispDoc for both platforms", tool("--lispDoc", "uart-start")[1].count("### uart-start") == 2)

    code, out = tool("--lispRun", "(+ 1 2)")
    ok("--lispRun", code == 0 and out == "> 3\n", out)
    code, out = tool("--lispRun", '(def a 5) (print "a is " a) (set-current a) ; the end')
    ok("--lispRun with more than one expression", code == 0 and '"a is "\n5\n' in out and "Sent: set-current 5" in out, out)
    ok("--lispRun with an error", tool("--lispRun", "(car 1 2 3)")[0] == 1)
    ok("--lispRun with brackets that do not match", tool("--lispRun", "(+ 1 2")[0] == 1)
    main, lib = program()
    main.write_text(MAIN.replace("set-curent", "set-current").replace("(twice)", "(twice 1)"))
    code, out = tool("--lispRun", str(main) + ":(twice 4)")
    ok("--lispRun with the functions of a file", code == 0 and out == "> 8\n", out)
    main.write_text('(import "lib/lib.lisp" \'lib)\n(read-eval-program lib)\n(print (twice 21))\n(loopwhile t { (set-duty 0.1) (sleep 0.1) })\n')
    code, out = tool("--lispRun", main)
    ok("--lispRun with a file", code == 0 and "42" in out and "Sent: set-duty 0.1" in out and "Stopped after" in out, out)


def inside():
    """The server of a VESC Tool with its window."""
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    conf = HOME / "config" / "VESC" / "VESC Tool.conf"
    conf.parent.mkdir(parents=True, exist_ok=True)
    before = conf.read_text() if conf.exists() else ""
    conf.write_text(before + "\n[scripting]\nlispServer=true\nlispServerPort=%d\n" % port)
    p = subprocess.Popen([TOOL], env={**env, "QT_QPA_PLATFORM": "offscreen"}, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        c = None
        for _ in range(120):
            try:
                c = Client(port)
                break
            except OSError:
                time.sleep(0.5)
        ok("port: VESC Tool listens", c is not None)
        if c:
            basics(c, "port: ")
            second = Client(port)
            second.start()
            ok("port: two editors", second.at("hover", HOME / "x.lisp", "x", "x") is None)
            c.end()
            ok("port: the end", c.messages.get(timeout=10) is None and not c.garbage, c.garbage)
            web = Client(port)
            web.write(b"POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 2\r\n\r\n{}")
            ok("port: a website gets nothing", web.messages.get(timeout=10) is None and not web.garbage, web.garbage)
            ok("port: VESC Tool goes on", p.poll() is None and "result" in second.ask("shutdown"))
            with open("/proc/net/tcp") as f:  # Only for this computer
                listens = [l.split()[1] for l in f if l.split()[3] == "0A" and l.split()[1].endswith(":%04X" % port)]
            ok("port: only for this computer", listens == ["0100007F:%04X" % port], listens)
    finally:
        p.terminate()
        p.wait(20)
        conf.write_text(before)


def mistake(path):
    """A copy next to the script with one letter or bracket less."""
    text = path.read_text(errors="replace")
    places = [m.start() + 1 for m in re.finditer(r"\([a-z-]{4,}|\)\)", text)]
    if not places or not os.access(path.parent, os.W_OK):
        return None
    at = random.Random(path.name).choice(places)
    copy = path.with_name("mistake-" + path.name)
    copy.write_text(text[:at] + text[at + 1:])
    return copy


def differences(path):
    """What the server shows for a script and the two options do not, or the other way around."""
    kinds = {1: "error", 2: "warning"}
    prefix = re.compile(r"^(Syntax error: )?Line \d+(, column \d+)?: ")
    res = []
    c = Client()  # A new one, as the files that were open before count as a part of the program
    c.start()
    c.open(path, path.read_text(errors="replace"))
    c.settle(False)
    server = sorted((l, code or kinds[s], m.replace("\n", " ")) for l, s, m, code in c.problems(path))
    if c.end() != 0 or c.garbage:
        res.append(("the end", c.garbage))

    name = os.path.relpath(path, HOME)
    out = tool("--lispCheck", path)[1].split("\n")
    rows = [r[len(name) + 1:].split(": ", 2) for r in out if r.startswith(name + ":")]
    check = sorted((int(l), k, t) for l, k, t in rows if k != "note")
    unknown = [n for l, k, t in rows if k == "note" for n in t.split(": ", 1)[1].split(", ")]
    if server != check:
        res.append(("--lispCheck", [r for r in server + check if (r in server) != (r in check)][:4]))

    if not HAS_ASSISTANT:
        return path.name, res, len(server), len(unknown)
    ai = []
    for row in filter(None, tool("--lispAiCheck", path)[1].split("\n")):
        if len(row.split("\t")) < 3:
            continue  # A text can have more lines
        line, kind, text = row.split("\t", 2)
        text = prefix.sub("", text)
        ai.append((int(line), text[:1].upper() + text[1:]))
    own = [(l, t) for l, k, t in server if k != "bytecode"]
    missing = [i for i in ai if i[0] > 0 and not any(i[0] == l and t.startswith(i[1]) for l, t in own) and
               not any("`%s`" % n in i[1] for n in unknown)]
    extra = [i for i in own if not any(i[0] == l and i[1].startswith(t) for l, t in ai) and not any(l == 0 for l, _ in ai)]
    # Nothing else is shown when a C block cannot be translated, as in the editor
    if (missing or extra) and not any(t.startswith("C code: ") for _, t in own):
        res.append(("--lispAiCheck", (missing[:3], extra[:3])))
    return path.name, res, len(server), len(unknown)


def compare(folder):
    """The server and the two options have to agree about every script. It works on a copy of the folder."""
    copy = HOME / "compare" / Path(folder).resolve().name
    shutil.copytree(folder, copy, ignore=shutil.ignore_patterns(".git", ".claude"))
    files = sorted(p for p in copy.rglob("*") if p.suffix in (".lisp", ".lbm") and p.is_file())
    files += [m for m in map(mistake, files) if m]
    with ThreadPoolExecutor(3) as pool:
        results = list(pool.map(differences, files))
    for name, res, _, _ in results:
        for what, difference in res:
            ok("compare: %s with %s" % (name, what), False, difference)
    ok("compare: %d scripts with %d messages and %d names that are not shown" %
       (len(files), sum(r[2] for r in results), sum(r[3] for r in results)), len(files) > 0)


c = Client()
basics(c, "")
ok("the end of stdin and stdout", c.end() == 0 and not c.garbage, c.garbage)
details()
options()
inside()
for folder in sys.argv[2:]:
    compare(folder)
print("%d failed" % failed if failed else "All passed")
sys.exit(1 if failed else 0)

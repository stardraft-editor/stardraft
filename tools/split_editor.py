"""Splits the editor's one translation unit (apps/editor/main_sdl.cpp and its .inc files) into parts that compile at the
same time, for the quick development build (CMakeLists.txt: stardraft_quick). The sources stay as they are.

usage: python3 -I tools/split_editor.py --out <folder> --parts <n> [--root <repository>]

Writes <folder>/part<k>.cpp. Each part has the whole editor in its order, but the body of a namespace's function is in one
part only: the others have its declaration. Types, templates, constexpr and variables are in each part. The anonymous
namespace has a name here, and the variables are `inline`: the linker keeps one of each, and they start in the order of
the file. A file is written only when its text changes, so after a change in a function's body only its part compiles
again. The parts keep their .inc files between runs (<folder>/parts.txt).
Errors name the .inc file and its line. A construct that this script does not know gives a compiler or linker error in
the quick build only; CI builds it (the job windows-targets).
"""

import argparse
import hashlib
import os
import pickle
import re
import sys

NAME = "editor_split"
TOKEN = re.compile(r'''//(?:[^\n\\]|\\.|\\\n)*|/\*.*?\*/|(?:u8|u|U|L)?R"([^(\s]*)\(.*?\)\1"|"(?:\\.|[^"\\\n])*"|(?<![0-9A-Za-z_])(?:u8|u|U|L)?'(?:\\.|[^'\\\n])+'|^[ \t]*\#(?:[^\n\\/]|\\.|\\\n|/(?![/*])|/\*.*?\*/)*|[{}();=\[\]]''', re.S | re.M)


class Item:
    """kind: raw (as it is: directives, types, templates), var, def (a function with a body), open, close, inc."""

    def __init__(self, kind, text, line, decl="", body=""):
        self.kind, self.text, self.line, self.decl, self.body = kind, text, line, decl, body


def bare(s):
    """The text with no comments; a comment becomes a space, a directive stays on its own line."""
    def one(m):
        t = m.group(0)
        return " " if t.startswith(("//", "/*")) else re.sub(r"/\*.*?\*/", " ", t, flags=re.S) if t.lstrip().startswith("#") else t
    return TOKEN.sub(one, s)


def squeezed(s):
    return re.sub(r"[ \t]*\n\s*", "\n", bare(s)).strip()


def untemplated(s):
    """The text with no <...> (of template arguments)."""
    before = None
    while before != s:
        before, s = s, re.sub(r"(?<=[\w>])\s*<[^<>;{}]*>", "", s)
    return s


def drop(words, s):
    """Takes `static`/`inline` from the start of a declaration (after [[...]] and other specifiers)."""
    m = re.match(r"(?:\s|//[^\n]*\n|/\*.*?\*/|\[\[.*?\]\]|\b(?:static|inline|constexpr|const|extern|thread_local|explicit)\b)*", s, re.S)
    head = re.sub(r"(//[^\n]*|/\*.*?\*/)|\b(?:%s)\b[ \t]*" % "|".join(words), lambda x: x.group(1) or "", s[:m.end()], flags=re.S)
    return head + s[m.end():]


def with_inline(s):
    s = drop(["static", "inline"], s)
    m = re.match(r"(?:\s|//[^\n]*\n|/\*.*?\*/|\[\[.*?\]\])*", s, re.S)
    rest = s[m.end():]
    t = re.match(r"template\s*<\s*>\s*", rest)
    return s[:m.end()] + (t.group(0) + "inline " + rest[t.end():] if t else "inline " + rest)


def parse(text, name):
    items = []
    line_at = [0]

    def line(pos):
        return text.count("\n", 0, pos) + 1

    start = 0  # the statement's start
    depth = 0  # of any brackets inside it
    kind = None  # of the braces that are open in it: fn, type, init
    head_end = body_at = None
    equals = colon = False
    pending_if = 0

    def emit(kind_, a, b, **kw):
        items.append(Item(kind_, text[a:b], line(a), **kw))

    pos = 0
    toks = list(TOKEN.finditer(text))
    i = 0
    braces = []
    while i < len(toks):
        m = toks[i]
        t = m.group(0)
        i += 1
        c = t[:1]
        if t.startswith(("//", "/*")) or c in "\"'" or re.match(r'(?:u8|u|U|L)?R?["\']', t):
            continue
        if t.lstrip().startswith("#"):
            if depth == 0 and not bare(text[start:m.start()]).strip():
                emit("raw", start, m.start())
                inc = re.match(r'\s*#\s*include\s*"([^"]+\.inc)"', t)
                emit("inc" if inc else "raw", m.start(), m.end())
                start = m.end()
            continue
        if c in "([":
            depth += 1
        elif c in ")]":
            depth -= 1
        elif c == "=" and depth == 0 and not equals:
            # (not operator=, ==, <=, ...)
            before = bare(text[start:m.start()])
            if not re.search(r"operator\s*[-+*/%^&|<>!=]*$", before) and not re.search(r"[<>!=]$", before):
                equals = True
        elif c == "{":
            if depth == 0 and kind is None:
                h = bare(text[start:m.start()]).strip()
                h1 = re.sub(r"(?m)^[ \t]*#.*$", "", h).strip()
                if re.match(r"(inline\s+)?namespace\b[^=]*$", h1) or re.match(r'extern\s+"C"$', h1):
                    ns = text[start:m.end()]
                    if re.match(r"namespace$", h1):
                        k = ns.rindex("namespace")
                        ns = ns[:k] + "inline namespace " + NAME + ns[k + 9:]
                    items.append(Item("open", ns, line(start)))
                    start = m.end()
                    braces.append("ns")
                    continue
                nt = re.sub(r"^template\s*<.*?>\s*(?=struct|class|union)", "", h1, flags=re.S)
                if equals:
                    kind = "init"
                elif re.match(r"(?:(?:typedef|static|const|constexpr|inline)\s+)*(?:struct|class|union|enum)\b", nt) and not re.search(r"\)\s*(?:const\s*)?(?:noexcept\s*)?$", h1):
                    kind = "type"
                elif ")" in h1:
                    kind = "fn"
                    body_at = m.start()
                else:
                    kind = "init"
                head_end = m.start()
                braces.append(kind)
                depth += 1
                continue
            braces.append("in")
            depth += 1
        elif c == "}":
            if not braces:
                raise SyntaxError(f"{name}:{line(m.start())}: a }} with no {{")
            b = braces.pop()
            if b == "ns":
                emit("raw", start, m.start())
                emit("close", m.start(), m.end())
                start = m.end()
                continue
            depth -= 1
            if depth == 0 and kind == "fn":
                # `: a{1}, b(2) {`: braces of a constructor's initializers are not the body
                nxt = next((x.group(0) for x in toks[i:] if not x.group(0).startswith(("//", "/*"))), "")
                between = bare(text[m.end():toks[i].start() if i < len(toks) else len(text)]).strip() if i < len(toks) else ""
                init_list = re.search(r"\)\s*(?:noexcept\s*)?:(?!:)", bare(text[start:body_at]))
                if init_list and (between.startswith(",") or nxt == "{" and not between):
                    # (go on to the body)
                    kind = None if nxt == "{" and not between else kind
                    if kind is None:
                        braces.append("fn")
                        body_at = toks[i].start()
                        kind = "fn"
                        depth += 1
                        i += 1
                    continue
                function(items, text, start, body_at, m.end(), line)
                start, kind, equals = m.end(), None, False
        elif c == ";" and depth == 0:
            statement(items, text, start, m.end(), kind, equals, line, head_end)
            start, kind, equals = m.end(), None, False
    if braces:
        raise SyntaxError(f"{name}: {len(braces)} open braces at the end")
    emit("raw", start, len(text))
    return [x for x in items if x.text]


def function(items, text, a, body, b, line):
    whole, head = text[a:b], text[a:body]
    h = re.sub(r"(?m)^[ \t]*#.*$", "", bare(head)).strip()
    if re.match(r"template\s*<\s*>", h):
        items.append(Item("raw", with_inline(whole), line(a)))
    elif re.match(r"template\b", h):
        items.append(Item("raw", whole, line(a)))
    elif re.search(r"\b(constexpr|consteval)\b", h.split("(")[0]) or re.search(r"\b(auto|decltype\s*\(\s*auto\s*\))[\s&*]", h.split("(")[0] + " ") and "->" not in h:
        items.append(Item("raw", with_inline(whole), line(a)))
    else:
        sign = re.split(r"\)\s*(?:noexcept\s*)?:(?!:)", h)[0]
        # a member's or a named scope's function (X::f): it has its declaration in the class
        args = h.index("(")
        op = re.search(r"\boperator\b", h)
        front = h[:op.start() if op else args]
        member = re.search(r"(?:\w|>)\s*::\s*~?\s*\w*\s*$", front) is not None
        decl = "" if member or re.search(r"\b(main|wWinMain|WinMain)\s*$", front) else squeezed(drop(["static", "inline"], head)) + ";"
        items.append(Item("def", drop(["static", "inline"], whole), line(a), decl=decl))


def statement(items, text, a, b, kind, equals, line, head_end):
    s = text[a:b]
    h = re.sub(r"(?m)^[ \t]*#.*$", "", bare(s)).strip()
    if h == ";" or re.match(r"(using|typedef|static_assert|extern|friend|template|namespace)\b", h):
        items.append(Item("raw", s, line(a)))
        return
    if kind == "type":
        tail = bare(s)[bare(s).rindex("}") + 1:].strip(" \t\n;")
        if not tail and not equals:
            made = members(s, line(a))
            if made:
                items.append(Item("raw", made[0], line(a)))
                items.extend(made[1])
                return
        items.append(Item("raw", with_inline(s) if tail or equals else s, line(a)))
        return
    if not equals and kind is None:
        if re.match(r"(?:struct|class|union|enum)\b[^()=]*;$", h) and len(re.sub(r"[;:]", " ", h).split()) <= 4 and not re.match(r"(?:struct|class|union)\s+\w+\s+\w+", h):
            items.append(Item("raw", s, line(a)))
            return
        call = re.search(r"\((.*)\)", untemplated(h), re.S)
        if call:  # a function's declaration; `T x(1);` and `T x(gHost);` are variables
            if not re.match(r"""\s*(?:[-\d"'{&!*]|L"|nullptr|true|false|[gk][A-Z]\w*\s*(?:[,.(]|$)|[a-z]\w*\(\s*\)\s*$)""", call.group(1)):
                items.append(Item("raw", drop(["static", "inline"], s), line(a)))
                return
    items.append(Item("var", with_inline(s), line(a)))


SPECIFIER = re.compile(r"\s*(?:(?:public|private|protected)\s*:(?!:)|(?:static|virtual|explicit|inline)\b|\[\[.*?\]\])", re.S)


def members(s, first_line, outer=""):
    """A class with its member functions' bodies taken out: (the class with declarations, the definitions after it).
    What is not plain (templates, constexpr, deduced types, #if in the class) stays in the class. None: nothing to take out."""
    head = re.match(r"\s*(?:struct|class)\s+(?:alignas\([^)]*\)\s*)?(\w+)\s*(?:final\s*)?(?::(?!:)[^{;]*)?\{", hidden(s))
    if not head:
        return None
    name, open_at = head.group(1), head.end() - 1
    toks = [m for m in TOKEN.finditer(s) if m.start() > open_at and not m.group(0).startswith(("//", "/*")) and not re.match(r'(?:u8|u|U|L)?R?["\']', m.group(0))]
    full = outer + name
    cuts, defs = [], []
    start, i, depth, equals = open_at + 1, 0, 0, False
    while i < len(toks):
        m = toks[i]
        c = m.group(0)[:1]
        if m.group(0).lstrip().startswith("#"):
            return None
        i += 1
        if c in "([":
            depth += 1
        elif c in ")]":
            depth -= 1
        elif c == "=" and depth == 0 and not re.search(r"operator\s*[-+*/%^&|<>!=]*$|[<>!=]$", bare(s[start:m.start()])):
            equals = True
        elif c == ";" and depth == 0:
            start, equals = m.end(), False
        elif c == "}" and depth == 0:
            break
        elif c == "{" and depth > 0:
            i = after(toks, i)
        elif c == "{":
            h = bare(s[start:m.start()])
            nested = re.match(r"(?:\s*(?:public|private|protected)\s*:(?!:))*\s*(?:struct|class)\s+\w+", h)
            is_fn = not equals and not nested and ")" in untemplated(h) and not re.match(r"(?:\s*(?:public|private|protected)\s*:(?!:))*\s*(?:union|enum)\b", h)
            if is_fn:
                body = m.start()
                k = re.search(r"\)\s*(?:noexcept\s*)?:(?!:)", h)
                if k:  # a constructor's initializers: `a{1}` has a name before its brace, the body has not
                    while not re.search(r"[)}]\s*$", bare(s[start:body])):
                        i = after(toks, i)
                        while i < len(toks) and toks[i].group(0) != "{":
                            i = i + 1
                        if i >= len(toks):
                            return None
                        body = toks[i].start()
                        i += 1
                i = after(toks, i)
                end = toks[i - 1].end()
                d = outside(s[start:body], full, name)
                if d:
                    cuts.append((body if not k else start + colon_at(s[start:body]), end))
                    ln = first_line + s.count("\n", 0, body)
                    text = d + s[body:end]
                    defs.append(Item("def", text, ln - d.count("\n")))
                start = end
            else:
                b = m.start()
                i = after(toks, i)
                if nested and not equals and i < len(toks) and toks[i].group(0) == ";" and not bare(s[toks[i - 1].end():toks[i].start()]).strip():
                    lead = re.match(r"(?:\s*(?:public|private|protected)\s*:(?!:))*", hidden(s[start:b])).end() + start
                    end = toks[i - 1].end()
                    inner = members(s[lead:end], first_line + s.count("\n", 0, lead), full + "::")
                    if inner:
                        cuts.append((lead, end, inner[0]))
                        defs += inner[1]
                elif not nested:
                    equals = True  # (an initializer: what comes up to the ; is no function)
    if not defs:
        return None
    out, at = [], 0
    for cut in cuts:
        out.append(s[at:cut[0]])
        out.append(cut[2] if len(cut) > 2 else ";" + "\n" * s.count("\n", cut[0], cut[1]))
        at = cut[1]
    out.append(s[at:])
    return "".join(out), defs


def hidden(s):
    """The text with its comments as spaces, at the same places."""
    return TOKEN.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)) if m.group(0).startswith(("//", "/*")) else m.group(0), s)


def after(toks, i):
    """The token after the } of a { that is open (i: the token after the {)."""
    depth = 1
    while depth:
        depth += {"{": 1, "}": -1}.get(toks[i].group(0), 0)
        i += 1
    return i


def colon_at(head):
    m = re.search(r"\)\s*(?:noexcept\s*)?(:)(?!:)", hidden(head))
    return m.start(1)


def outside(head, full, name):
    """A member function's head, for its definition after the class. None: not a plain one."""
    h = bare(head)
    while True:
        m = SPECIFIER.match(h)
        if not m:
            break
        h = h[m.end():]
    if re.match(r"\s*(template|friend|constexpr|consteval|using|typedef)\b", h) or "#" in h or "= default" in h:
        return None
    op = re.search(r"\boperator\b", h)
    if op:
        return None
    # the arguments: the first ( that is not in <...>
    depth = 0
    at = None
    for k, c in enumerate(h):
        if c == "<":
            depth += 1
        elif c == ">" and h[k - 1:k] != "-":
            depth -= 1
        elif c == "(" and depth == 0:
            at = k
            break
    if at is None:
        return None
    m = re.search(r"(~?\s*\w+)\s*$", h[:at])
    if not m:
        return None
    fn, kind = m.group(1), h[:m.start()].strip()
    # the arguments with no defaults
    depth, k, args, skip, ended = 0, at, [], False, None
    literal = None
    while k < len(h):
        c = h[k]
        if literal:
            if c == "\\":
                if not skip:
                    args.append(h[k:k + 2])
                k += 2
                continue
            if c == literal:
                literal = None
        elif c in "\"'":
            literal = c
        elif c in "([{" or c == "<" and not skip:
            depth += 1
        elif c in ")]}" or c == ">" and not skip and h[k - 1] != "-":
            depth -= 1
            if depth == 0:
                args.append(c)
                ended = k + 1
                break
        elif c == "=" and depth == 1:
            skip = True
            # a default's < and > are not counted: its end is a , or ) at this depth, and a template's , is not one
            rest = h[k + 1:]
            n = default_end(rest)
            if n is None:
                return None
            k += 1 + n
            skip = False
            continue
        args.append(c)
        k += 1
    if ended is None:
        return None
    tail = h[ended:]
    colon = re.match(r"\s*(?:noexcept\s*)?:(?!:)", tail)
    if not colon:
        tail = re.sub(r"\b(?:override|final)\b", "", tail)
    if re.search(r"\b(?:auto|decltype)\b", kind) and "->" not in tail:
        return None
    if fn.lstrip("~ ") == name and not kind:
        return f"\n{full}::{fn}{''.join(args)}{tail}"
    if not kind:
        return None
    if "->" in tail:
        return f"\nauto {full}::{fn}{''.join(args)}{tail}"
    return f"\nauto {full}::{fn}{''.join(args)}{tail.rstrip()} -> {kind} "


def default_end(s):
    """Where a default argument ends: at a , or ) that is in no bracket."""
    depth = angle = 0
    k = 0
    while k < len(s):
        c = s[k]
        if c in "\"'":
            e = re.match(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'', s[k:])
            if not e:
                return None
            k += e.end()
            continue
        if c in "([{":
            depth += 1
        elif c in ")]}":
            if depth == 0:
                return k
            depth -= 1
        elif c == "<" and re.search(r"\w$", s[:k]):
            angle += 1
        elif c == ">" and angle:
            angle -= 1
        elif c == "," and depth == 0 and angle == 0:
            return k
        k += 1
    return None


class Editor:
    def __init__(self, root, cache=None):
        self.cache = {} if cache is None else cache  # path: (the text's hash, its items)
        self.dir = os.path.join(root, "apps", "editor")
        self.files, self.order = {}, []

    def load(self, path):
        path = os.path.normpath(path)
        if path in self.files:
            raise SyntaxError(f"{path} is included two times")
        with open(path, encoding="utf-8-sig", newline="") as f:
            text = f.read().replace("\r\n", "\n")
        folder = os.path.dirname(path)

        def absolute(m):
            for d in (folder, self.dir):
                p = os.path.join(d, m.group(2))
                if os.path.exists(p):
                    return m.group(1) + os.path.normpath(p).replace("\\", "/") + '"'
            return m.group(0)
        text = re.sub(r'(?m)^([ \t]*#[ \t]*include[ \t]*")([^"]+)"', absolute, text)
        key = hashlib.sha256(text.encode("utf-8")).hexdigest()
        if self.cache.get(path, ("",))[0] != key:
            self.cache[path] = (key, parse(text, path))
        items = self.cache[path][1]
        self.files[path] = items
        self.order.append(path)
        for x in items:
            if x.kind == "inc":
                x.path = os.path.normpath(re.search(r'"([^"]+)"', x.text).group(1))
                self.load(x.path)
        return items

    def size(self, path):
        return sum(len(x.text) for x in self.files[path] if x.kind == "def")

    def write(self, path, mine, out):
        """The file's text in a part: with the bodies (mine), or with the declarations."""
        own = path in mine
        at = 0  # the line of `path` that the next text is on (0: unknown)
        slashed = path.replace("\\", "/")
        for x in self.files[path]:
            if x.kind == "inc":
                out.append("\n")
                self.write(x.path, mine, out)
                at = 0
                continue
            if own:
                if at != x.line:
                    out.append(f'\n#line {x.line} "{slashed}"\n')
                out.append(x.text)
                at = x.line + x.text.count("\n")
            else:
                s = x.decl if x.kind == "def" else squeezed(x.text)
                if s:
                    out.append(s + "\n")
        out.append("\n")


def assign(ed, parts, before):
    """Each file's part: as at the last run; else the smallest part. All anew when the parts became uneven."""
    sizes = {p: ed.size(p) for p in ed.order}
    where = {p: before[p] for p in ed.order if p in before and before[p] < parts}
    load = [0] * parts
    for p, k in where.items():
        load[k] += sizes[p]
    if where and max(load) > 1.4 * sum(sizes.values()) / parts:
        where, load = {}, [0] * parts
    for p in sorted((p for p in ed.order if p not in where), key=lambda p: (-sizes[p], p)):
        k = load.index(min(load))
        where[p] = k
        load[k] += sizes[p]
    return where


def put(path, text):
    data = text.encode("utf-8")
    try:
        with open(path, "rb") as f:
            if f.read() == data:
                return False
    except OSError:
        pass
    with open(path, "wb") as f:
        f.write(data)
    return True


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    ap.add_argument("--out", required=True)
    ap.add_argument("--parts", type=int, required=True)
    a = ap.parse_args()
    # The files that did not change since the last run are not read again (parsed.bin: for this script and this Python only).
    with open(os.path.abspath(__file__), "rb") as f:
        version = hashlib.sha256(f.read() + sys.version.encode()).digest()
    kept_items, old = os.path.join(a.out, "parsed.bin"), b""
    if os.path.exists(kept_items):
        with open(kept_items, "rb") as f:
            old = f.read()
    ed = Editor(os.path.abspath(a.root), pickle.loads(old[32:]) if old[:32] == version else {})
    top = os.path.normpath(os.path.join(ed.dir, "main_sdl.cpp"))
    try:
        ed.load(top)
    except SyntaxError as e:
        sys.exit(f"split_editor: {e}")
    os.makedirs(a.out, exist_ok=True)
    with open(kept_items, "wb") as f:
        f.write(version + pickle.dumps({p: ed.cache[p] for p in ed.order}))
    kept, before = os.path.join(a.out, "parts.txt"), {}
    if os.path.exists(kept):
        with open(kept, encoding="utf-8") as f:
            for l in f:
                k, _, p = l.rstrip("\n").partition(" ")
                before[os.path.join(ed.dir, p)] = int(k)
    where = assign(ed, a.parts, before)
    put(kept, "".join(f"{where[p]} {os.path.relpath(p, ed.dir)}\n" for p in ed.order))
    changed = 0
    for k in range(a.parts):
        # (SDL_main.h has the program's entry on Windows: only the part with main() takes it)
        out = [] if where[top] == k else ["#define SDL_MAIN_NOIMPL\n"]
        ed.write(top, {p for p in ed.order if where[p] == k}, out)
        changed += put(os.path.join(a.out, f"part{k}.cpp"), "".join(out))
    print(f"split_editor: {len(ed.order)} files in {a.parts} parts, {changed} changed")


if __name__ == "__main__":
    main()

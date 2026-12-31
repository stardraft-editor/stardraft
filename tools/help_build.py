#!/usr/bin/env python3
"""Builds the help pages (website/help/*.html) for the program and for the web, and checks them.

usage: python3 -I tools/help_build.py [--check] [--cpp <file>] [--site <folder>]
       python3 -I tools/help_build.py --since-1.0 with each of these: the pages with the parts about the features of 1.0
       python3 -I tools/help_build.py --convert <page.md>...

  --check          only the checks (the default when no output is given)
  --convert        makes each old Markdown page (docs/help/<page>.md) website/help/<page>.html (the HTML that the
                   build made from it, links to page.html) and removes the .md; then the checks
  --cpp <file>     the C++ source with the pages for the program (include/stardraft/help.h, help_data); the build
                   (CMakeLists.txt) makes it. The file is written only when its text changes.
  --site <folder>  the pages for GitHub Pages: <folder>/<page>.html with the list of pages and a search, and
                   pages.json (the pages for the program, which loads them from the web), and the same in each
                   language in <folder>/<code>/ (.github/workflows/website.yml publishes the folder as /help/)
  --todo <page>    writes the English texts of a page that have no line in website/help/lang/<page>.tsv, one on a line

The checks (a problem: exit 1 and no output):
  - each link to a page (name.html) goes to a page that is there, and each link to a place (#id) to a heading that is
    there;
  - the index (index.html) links to each page;
  - each page other than the index has the heading "Sources and credits";
  - each translation has the links, the <code> texts and the other elements of its English text;
  - each field of units.dat, weapons.dat, flingy.dat, sprites.dat, images.dat, upgrades.dat, techdata.dat,
    orders.dat, sfxdata.dat and portdata.dat (src/data/dat_schema.inc) has a heading on its page (<dat>-dat.html),
    with the id that the program opens on F1 (include/stardraft/help.h: helpFieldTopic).

A page (website/help/<page>.html) is the body of an HTML page: no <html>, <head> or <body>. The program's help window
shows these elements: <h1>, <h2> and <h3> (each with an id), <p>, <ul>/<ol> with <li>, <table> with <tr>, <th> and
<td>, <pre><code>, <blockquote>, <hr>, and in a line <code>, <strong>, <em> and <a href="page.html#id">. The first <h1>
is the page's title. The text of a section (for the search) is the text from its heading to the next heading.
<!-- comments --> are left out. <!-- since 1.0: ... --> is a part about a feature that comes with 1.0 (docs/spec/shell.md
SHL-150): --since-1.0 puts it in, else it is left out. The build of a program that has these features gives the option, and
the website from the release of 1.0 (.github/workflows/website.yml). The checks are done with these parts and without them.

The translations are in website/help/lang/<page>.tsv: a first line with the languages' codes (en, ko, es, ru, zh, fr,
pt, de), then a line for each text of the page (what is in an <h1>-<h4>, <p>, <li>, <td> or <th>, as the page has it,
its line breaks as spaces), the English one first. A text has one line, in the file of one of the pages that have it.
A text with no line, or with an empty place in a language, shows in English there: change an English text, and its
line needs the new text too. window.tsv has the words of the web pages' own parts (the search, the footer).

Until they are made HTML, leftover Markdown pages in docs/help (<page>.md) are read too and made HTML here: headings
(#, ##, ###, with "{#id}" at the end for an id of your own; else the id is made from the text), paragraphs, lists
(- and 1.), tables (| a | b |), code blocks (```), > quotes, ---, and in a line `code`, **bold**, *italic* and
[links](page.md#id). A link to page.md or page.html goes to the page. A page must not be in both folders.
Only the standard library: no packages to install.
"""

import argparse
import html
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HELP = os.path.join(ROOT, "website", "help")
OLD_HELP = os.path.join(ROOT, "docs", "help")  # (leftover Markdown pages, until they are made HTML)
SCHEMA = os.path.join(ROOT, "src", "data", "dat_schema.inc")
ONLINE = "https://stardraft.app/help/"
REPO = "https://github.com/stardraft-editor/stardraft"
LANG = os.path.join(HELP, "lang")
LANGUAGES = {"en": "English", "ko": "한국어", "es": "Español", "ru": "Русский", "zh": "简体中文", "fr": "Français",
             "pt": "Português (Brasil)", "de": "Deutsch"}
DATS = ["units", "weapons", "flingy", "sprites", "images", "upgrades", "techdata", "orders", "sfxdata", "portdata"]


def anchor(text):
    """include/stardraft/help.h: helpAnchor."""
    return "-".join(re.findall(r"[A-Za-z0-9]+", text)).lower()


# --- Markdown -------------------------------------------------------------------------------------------------------

INLINE = re.compile(r"`([^`]+)`|\*\*(.+?)\*\*|\*(.+?)\*|\[([^\]]+)\]\(([^)\s]+)\)|<(https?://[^>\s]+)>")


def inline(text, links):
    """A line's Markdown as HTML; each link's target goes into `links`."""
    out, pos = [], 0
    for m in INLINE.finditer(text):
        out.append(html.escape(text[pos:m.start()], quote=False))
        code, bold, italic, label, href, auto = m.groups()
        if code is not None:
            out.append("<code>" + html.escape(code, quote=False) + "</code>")
        elif bold is not None:
            out.append("<strong>" + inline(bold, links) + "</strong>")
        elif italic is not None:
            out.append("<em>" + inline(italic, links) + "</em>")
        elif label is not None:
            links.append(href)
            out.append('<a href="%s">%s</a>' % (html.escape(page_href(href)), inline(label, links)))
        else:
            links.append(auto)
            out.append('<a href="%s">%s</a>' % (html.escape(auto), html.escape(auto, quote=False)))
        pos = m.end()
    out.append(html.escape(text[pos:], quote=False))
    return "".join(out)


def page_href(href):
    """A link to a page (name.md#id, in a Markdown page) goes to its HTML page (name.html#id)."""
    m = re.match(r"^([A-Za-z0-9_-]+)\.md(#.*)?$", href)
    return m.group(1) + ".html" + (m.group(2) or "") if m else href


def plain(fragment):
    """The text of an HTML fragment (for the search)."""
    return html.unescape(re.sub(r"<[^>]+>", "", fragment))


class Page:
    def __init__(self, name, path):
        self.name, self.path = name, path
        self.title = ""
        self.html = ""
        self.sections = []  # [id, title, level, [text parts]]
        self.ids = set()
        self.links = []  # (line, href)

    def problem(self, line, text):
        return "%s:%d: %s" % (os.path.relpath(self.path, ROOT).replace("\\", "/"), line, text)


HEADING = re.compile(r"^(#{1,3})\s+(.*?)(?:\s+\{#([A-Za-z0-9_-]+)\})?\s*$")
LIST_ITEM = re.compile(r"^(\s*)([-*]|\d+\.)\s+(.*)$")


def convert(page, lines, problems):
    out = []
    section = None

    def add_text(fragment):
        if section is not None:
            section[3].append(plain(fragment))
        out.append(fragment)

    i = 0
    while i < len(lines):
        line = lines[i]
        n = i + 1
        stripped = line.strip()
        if not stripped:
            i += 1
            continue
        if stripped.startswith("```"):
            code = []
            i += 1
            while i < len(lines) and not lines[i].strip().startswith("```"):
                code.append(lines[i])
                i += 1
            i += 1
            add_text("<pre><code>" + html.escape("\n".join(code), quote=False) + "</code></pre>\n")
            continue
        m = HEADING.match(line)
        if m:
            level, text, own = len(m.group(1)), m.group(2), m.group(3)
            hid = own or anchor(text)
            if hid in page.ids:
                problems.append(page.problem(n, 'two headings have the id "%s"' % hid))
            page.ids.add(hid)
            links = []
            body = inline(text, links)
            page.links += [(n, h) for h in links]
            if level == 1 and not page.title:
                page.title = plain(body)
            section = [hid, plain(body), level, [], level]
            page.sections.append(section)
            out.append('<h%d id="%s">%s</h%d>\n' % (level, hid, body, level))
            i += 1
            continue
        if re.match(r"^-{3,}$", stripped):
            out.append("<hr>\n")
            i += 1
            continue
        if stripped.startswith("|"):
            rows = []
            while i < len(lines) and lines[i].strip().startswith("|"):
                rows.append((i + 1, [c.strip() for c in lines[i].strip().strip("|").split("|")]))
                i += 1
            t = ["<table>\n"]
            for k, (rn, cells) in enumerate(rows):
                if k == 1 and all(re.match(r"^:?-+:?$", c) for c in cells):
                    continue
                tag = "th" if k == 0 and len(rows) > 1 and all(re.match(r"^:?-+:?$", c) for c in rows[1][1]) else "td"
                links = []
                t.append("<tr>" + "".join("<%s>%s</%s>" % (tag, inline(c, links), tag) for c in cells) + "</tr>\n")
                page.links += [(rn, h) for h in links]
            t.append("</table>\n")
            add_text("".join(t))
            continue
        if stripped.startswith(">"):
            quote = []
            while i < len(lines) and lines[i].strip().startswith(">"):
                quote.append((i + 1, lines[i].strip()[1:].strip()))
                i += 1
            links = []
            body = " ".join(inline(q, links) for _, q in quote)
            page.links += [(quote[0][0], h) for h in links]
            add_text("<blockquote><p>" + body + "</p></blockquote>\n")
            continue
        m = LIST_ITEM.match(line)
        if m:
            ordered = m.group(2)[0].isdigit()
            items = []
            while i < len(lines):
                m = LIST_ITEM.match(lines[i])
                if m and (m.group(2)[0].isdigit()) == ordered:
                    items.append((i + 1, [m.group(3).strip()]))
                elif lines[i].startswith("  ") and lines[i].strip() and items:
                    items[-1][1].append(lines[i].strip())  # (a line that goes on with the item)
                else:
                    break
                i += 1
            tag = "ol" if ordered else "ul"
            parts = ["<%s>\n" % tag]
            for ln, text in items:
                links = []
                parts.append("<li>" + inline(" ".join(text), links) + "</li>\n")
                page.links += [(ln, h) for h in links]
            parts.append("</%s>\n" % tag)
            add_text("".join(parts))
            continue
        para = []
        start = n
        while i < len(lines):
            s = lines[i].strip()
            if not s or HEADING.match(lines[i]) or s.startswith(("```", "|", ">")) or LIST_ITEM.match(lines[i]) or re.match(r"^-{3,}$", s):
                break
            para.append(s)
            i += 1
        links = []
        add_text("<p>" + inline(" ".join(para), links) + "</p>\n")
        page.links += [(start, h) for h in links]
    page.html = "".join(out)


# --- HTML pages ------------------------------------------------------------------------------------------------------

HTML_HEADING = re.compile(r"<h([1-3])\b([^>]*)>(.*?)</h\1\s*>", re.S | re.I)
HTML_ID = re.compile(r"""\bid\s*=\s*["']([^"']*)["']""", re.I)
HTML_HREF = re.compile(r"""<a\b[^>]*?\bhref\s*=\s*["']([^"']*)["']""", re.I)
HTML_COMMENT = re.compile(r"<!--.*?-->", re.S)
SINCE_10 = re.compile(r"<!-- since 1\.0:\s*(.*?)\s*-->", re.S)


def read_html(page, text, problems, since10):
    """A page in HTML: its ids, links, sections (heading, level and the text up to the next heading) and title."""
    if since10:
        text = SINCE_10.sub(lambda m: m.group(1), text)
    text = HTML_COMMENT.sub("", text)

    def line(pos):
        return text.count("\n", 0, pos) + 1

    for m in HTML_ID.finditer(text):
        hid = html.unescape(m.group(1))
        if hid in page.ids:
            problems.append(page.problem(line(m.start()), 'two elements have the id "%s"' % hid))
        page.ids.add(hid)
    for m in HTML_HREF.finditer(text):
        page.links.append((line(m.start()), html.unescape(m.group(1))))
    heads = list(HTML_HEADING.finditer(text))
    h2depth = 2  # the side bar's depth of the last <h2>: 3 for an <h2 class="sub">, a group under the <h2> before it
    for k, m in enumerate(heads):
        own = HTML_ID.search(m.group(2))
        if not own:
            problems.append(page.problem(line(m.start()), "the heading has no id"))
            continue
        title = plain(m.group(3)).strip()
        if m.group(1) == "1" and not page.title:
            page.title = title
        end = heads[k + 1].start() if k + 1 < len(heads) else len(text)
        level = int(m.group(1))
        if level == 2:
            sub = re.search(r"""\bclass\s*=\s*["']sub["']""", m.group(2))
            if sub and not any(s[2] == 2 and s[4] == 2 for s in page.sections):
                problems.append(page.problem(line(m.start()), 'an <h2 class="sub"> must come after an <h2> that has no class'))
            h2depth = 3 if sub else 2
        depth = 1 if level == 1 else 2 if level == 2 and h2depth == 2 else h2depth if level == 2 else h2depth + 1
        page.sections.append([html.unescape(own.group(1)), title, level, [plain(text[m.end():end])], depth])
    if not heads or plain(text[:heads[0].start()]).strip():
        problems.append(page.problem(1, "the page does not start with its title (an <h1> with an id)"))
    page.html = text.strip("\n") + "\n"


def read_pages(problems, since10):
    pages = {}
    files = [(HELP, f) for f in sorted(os.listdir(HELP)) if f.endswith(".html")]
    if os.path.isdir(OLD_HELP):
        files += [(OLD_HELP, f) for f in sorted(os.listdir(OLD_HELP)) if f.endswith(".md")]
    for folder, f in files:
        name = os.path.splitext(f)[0]
        rel = os.path.relpath(os.path.join(folder, f), ROOT).replace("\\", "/")
        if not re.match(r"^[a-z0-9-]+$", name):
            problems.append("%s: a page's file name has only a-z, 0-9 and -" % rel)
            continue
        if name in pages:
            problems.append("%s: the page is also website/help/%s.html: run python -I tools/help_build.py --convert %s "
                            "(it replaces the .html with the .md's text), or remove the .md" % (rel, name, rel))
            continue
        p = Page(name, os.path.join(folder, f))
        with open(p.path, encoding="utf-8") as fh:
            if f.endswith(".html"):
                read_html(p, fh.read(), problems, since10)
            else:  # (a Markdown page not yet made HTML)
                convert(p, fh.read().splitlines(), problems)
        if not p.title:
            problems.append(p.problem(1, "the page has no title"))
        pages[name] = p
    return pages


# --- The translations ------------------------------------------------------------------------------------------------

TEXT = re.compile(r"(<(h[1-4]|p|li|td|th)\b[^>]*>)(.*?)(</\2>)", re.S)
KEPT = re.compile(r"<code>.*?</code>|<[^>]+>", re.S)


def one_line(text):
    return " ".join(text.split())


def has_words(text):
    """A text to translate: it has a word outside its elements and its <code> texts."""
    return re.search(r"[A-Za-z]{2}", html.unescape(KEPT.sub("", text))) is not None


def page_texts(page):
    """The English texts of a page to translate, each one time, in their order."""
    return list(dict.fromkeys(t for t in (one_line(m.group(3)) for m in TEXT.finditer(page.html)) if has_words(t)))


def read_translations(problems):
    """website/help/lang/*.tsv: {language: {English text: translation}}."""
    tables = {code: {} for code in LANGUAGES if code != "en"}
    first = {}
    for f in sorted(os.listdir(LANG)) if os.path.isdir(LANG) else []:
        if not f.endswith(".tsv"):
            continue
        with open(os.path.join(LANG, f), encoding="utf-8") as fh:
            lines = fh.read().split("\n")
        codes = lines[0].split("\t")
        if codes != list(LANGUAGES):
            problems.append("website/help/lang/%s:1: the first line is not the languages (%s)" % (f, " ".join(LANGUAGES)))
            continue
        for n, line in enumerate(lines[1:], 2):
            if not line:
                continue
            where = "website/help/lang/%s:%d" % (f, n)
            cells = line.split("\t")
            if len(cells) != len(codes):
                problems.append("%s: %d texts, not %d" % (where, len(cells), len(codes)))
                continue
            if cells[0] in first:
                problems.append("%s: the text has a line already (%s)" % (where, first[cells[0]]))
                continue
            first[cells[0]] = where
            kept = sorted(KEPT.findall(cells[0]))
            for code, text in zip(codes[1:], cells[1:]):
                if text and sorted(KEPT.findall(text)) != kept:
                    problems.append("%s: %s does not have the same links, <code> texts and elements as the English text" % (where, code))
                elif text:
                    tables[code][cells[0]] = text
    return tables


def translated(pages, table, problems):
    """The pages in a language: each text that the table has in it, the others in English."""
    def text(m):
        found = table.get(one_line(m.group(3)))
        return m.group(1) + found + m.group(4) if found else m.group(0)

    out = {}
    for name, p in pages.items():
        t = Page(name, p.path)
        read_html(t, TEXT.sub(text, p.html), problems, False)  # (p.html: the parts of 1.0 are in it already, or out)
        out[name] = t
    return out


def check(pages, problems):
    if "index" not in pages:
        problems.append("website/help/index.html: there is no index")
        return []
    for p in pages.values():
        for n, href in p.links:
            if re.match(r"^[a-z]+:", href):
                continue  # (a place outside: not checked here)
            m = re.match(r"^(?:([A-Za-z0-9_-]+)\.(?:html|md))?(?:#([A-Za-z0-9_-]+))?$", href)
            if not m or not (m.group(1) or m.group(2)):
                problems.append(p.problem(n, 'the link "%s" is not to a page (name.html), a place (#id) or a web address' % href))
                continue
            target = pages.get(m.group(1)) if m.group(1) else p
            if target is None:
                problems.append(p.problem(n, 'the link "%s" goes to a page that is not there' % href))
            elif m.group(2) and m.group(2) not in target.ids:
                problems.append(p.problem(n, 'the link "%s" goes to a place that is not on the page %s' % (href, target.name)))
        if p.name != "index" and "sources-and-credits" not in p.ids:
            problems.append(p.problem(1, 'the page has no heading "Sources and credits"'))
    order = ["index"]
    for _, href in pages["index"].links:
        m = re.match(r"^([A-Za-z0-9_-]+)\.(?:html|md)(?:#|$)", href)
        if m and m.group(1) in pages and m.group(1) not in order:
            order.append(m.group(1))
    for name in sorted(pages):
        if name not in order:
            problems.append("%s: the index does not link to it" % os.path.relpath(pages[name].path, ROOT).replace("\\", "/"))
    # The .dat fields: each one's heading, with the id of helpFieldTopic.
    with open(SCHEMA, encoding="utf-8") as fh:
        fields = re.findall(r'^\s*\{"([a-z]+)", \d+, "([^"]*)"', fh.read(), re.M)
    for dat in DATS:
        p = pages.get(dat + "-dat")
        if p is None:
            problems.append("website/help/%s-dat.html: there is no page for %s.dat" % (dat, dat))
            continue
        for d, field in fields:
            hid = anchor(field.replace("Resarch", "Research"))
            if d == dat and hid not in p.ids:
                problems.append(p.problem(1, 'the field "%s" has no heading with the id "%s"' % (field, hid)))
    return order


# --- The program's pages (C++) --------------------------------------------------------------------------------------

def c_literals(text, size=1500):
    """A string as C string literals (each at most `size` bytes)."""
    data = text.encode("utf-8")
    parts = []
    for k in range(0, len(data), size):
        chunk = data[k:k + size]
        s = []
        for b in chunk:
            c = chr(b)
            if c == "\\":
                s.append("\\\\")
            elif c == '"':
                s.append('\\"')
            elif c == "\n":
                s.append("\\n")
            elif c == "?":
                s.append("\\?")  # (no trigraphs)
            elif 0x20 <= b < 0x7F:
                s.append(c)
            else:
                s.append("\\%03o" % b)
        parts.append('"' + "".join(s) + '"')
    return parts or ['""']


def c_parts(text):
    """A string as a list of C string literals, ending with nullptr (help_data's parts)."""
    return "{" + ", ".join(c_literals(text) + ["nullptr"]) + "}"


def c_str(text):
    """A short string as one C string (its literals side by side)."""
    return " ".join(c_literals(text))


def pages_stamp():
    """The pages' time: the last commit that changed website/help or docs/help (else the last commit; 0 without git),
    in Unix seconds. The program's pages and the web's pages.json both carry it: the program takes the web's only when they are as new."""
    here = os.path.dirname(os.path.abspath(__file__))
    for args in (["log", "-1", "--format=%ct", "--", "website/help", "docs/help"], ["log", "-1", "--format=%ct"]):
        try:
            out = subprocess.run(["git", "-C", os.path.join(here, ".."), *args], capture_output=True, text=True, timeout=20).stdout.strip()
            if out.isdigit():
                return int(out)
        except (OSError, subprocess.SubprocessError):
            pass
    return 0


# Under each page's title: the pages are new, and the readers' reports make them better.
WIP_NOTE = ('<blockquote><p>These help pages are a work in progress and will get better. When something is wrong, missing '
            'or not clear, tell us: use Send feedback about this page (or right-click the page and select Report feedback), '
            'or <a href="' + REPO + '/issues">report an issue on GitHub</a>.</p></blockquote>\n')


def write_cpp(pages, order, path):
    out = ["// Generated by tools/help_build.py from website/help/*.html. Do not edit.\n", '#include "stardraft/help.h"\n\n',
           "namespace stardraft::help_data {\n\n"]
    for k, name in enumerate(order):
        p = pages[name]
        out.append("static const char* const kHtml%d[] = %s;\n" % (k, c_parts(p.html)))
        for j, s in enumerate(p.sections):
            out.append("static const char* const kText%d_%d[] = %s;\n" % (k, j, c_parts(" ".join(" ".join(s[3]).split()))))
        out.append("static const Section kSections%d[] = {\n" % k)
        for j, s in enumerate(p.sections):
            out.append("    {%s, %s, %d, kText%d_%d, %d},\n" % (c_str(s[0]), c_str(s[1]), s[2], k, j, s[4]))
        out.append("};\n\n")
    out.append("const Page kPages[] = {\n")
    for k, name in enumerate(order):
        p = pages[name]
        out.append("    {%s, %s, kHtml%d, kSections%d, %d},\n" % (c_str(name), c_str(p.title), k, k, len(p.sections)))
    out.append("};\nconst int kPageCount = %d;\nconst long long kPagesStamp = %d;\n\n}  // namespace stardraft::help_data\n" % (len(order), pages_stamp()))
    text = "".join(out)
    old = None
    if os.path.exists(path):
        with open(path, encoding="utf-8") as fh:
            old = fh.read()
    if old != text:
        os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
        with open(path, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(text)


# --- The web pages --------------------------------------------------------------------------------------------------

CSS = """
:root { --bg: #ffffff; --text: #1f2328; --dim: #59636e; --line: #d1d9e0; --side: #f6f8fa; --accent: #0969da; --code: #eff1f3; }
@media (prefers-color-scheme: dark) {
  :root { --bg: #0d1117; --text: #e6edf3; --dim: #9198a1; --line: #3d444d; --side: #151b23; --accent: #4493f8; --code: #262c36; }
}
* { box-sizing: border-box; }
body { margin: 0; background: var(--bg); color: var(--text); font: 16px/1.55 -apple-system, "Segoe UI", "Noto Sans", Helvetica, Arial, sans-serif; }
a { color: var(--accent); text-decoration: none; }
a:hover { text-decoration: underline; }
.layout { display: flex; min-height: 100vh; }
nav { width: 290px; flex: none; background: var(--side); border-right: 1px solid var(--line); padding: 20px 16px;
      position: sticky; top: 0; height: 100vh; overflow-y: auto; }
nav .home { font-weight: 600; font-size: 18px; color: var(--text); display: block; margin-bottom: 12px; }
nav input { width: 100%; padding: 6px 10px; border: 1px solid var(--line); border-radius: 6px; background: var(--bg); color: var(--text); font: inherit; }
nav ul { list-style: none; padding: 0; margin: 14px 0 0; }
nav li a { display: block; padding: 4px 8px; border-radius: 6px; color: var(--text); }
nav li a.here { background: var(--line); font-weight: 600; }
nav ul.toc { margin: 2px 0 8px 12px; border-left: 1px solid var(--line); }
nav ul.toc ul { margin: 0 0 0 14px; }
nav ul.toc li { position: relative; }
nav ul.toc a { padding: 2px 8px 2px 22px; border-radius: 0 6px 6px 0; color: var(--dim); font-size: 14px; line-height: 1.4; }
nav ul.toc li.d3 > a, nav ul.toc li.d4 > a { font-size: 13px; }
nav ul.toc a.on { color: var(--accent); font-weight: 600; }
nav ul.toc li.has > ul { display: none; }
nav ul.toc li.has.open > ul { display: block; }
nav ul.toc .tw { position: absolute; left: 2px; top: 2px; width: 18px; height: 20px; padding: 0; border: 0; border-radius: 4px;
                 background: none; color: var(--dim); cursor: pointer; font-size: 11px; line-height: 20px; }
nav ul.toc .tw::before { content: "\\25B8"; }
nav ul.toc li.open > .tw::before { content: "\\25BE"; }
nav ul.toc .tw:hover { background: var(--line); color: var(--text); }
h2, h3 { scroll-margin-top: 12px; }
nav li.group { margin: 14px 0 4px; padding: 0 8px; color: var(--dim); font-size: 12px; font-weight: 600; text-transform: uppercase; letter-spacing: 0.04em; }
nav li.group:first-child { margin-top: 0; }
nav li .in { display: block; padding: 0 8px 4px; color: var(--dim); font-size: 13px; }
main { flex: 1; min-width: 0; max-width: 900px; padding: 24px 40px 60px; }
h1 { font-size: 32px; margin: 0 0 16px; padding-bottom: 8px; border-bottom: 1px solid var(--line); }
h2 { font-size: 25px; margin: 48px 0 12px; padding-bottom: 6px; border-bottom: 2px solid var(--line); }
h3 { font-size: 19px; margin: 28px 0 8px; padding-top: 14px; border-top: 1px solid var(--line); }
h2 + h3 { border-top: 0; padding-top: 0; }
code { background: var(--code); padding: 2px 5px; border-radius: 4px; font-size: 90%; }
pre { background: var(--code); padding: 12px; border-radius: 6px; overflow-x: auto; }
pre code { padding: 0; background: none; }
table { border-collapse: collapse; margin: 12px 0; display: block; overflow-x: auto; }
th, td { border: 1px solid var(--line); padding: 6px 12px; text-align: left; vertical-align: top; }
blockquote { margin: 12px 0; padding: 0 14px; color: var(--dim); border-left: 4px solid var(--line); }
blockquote p { margin: 0; }
h3 + blockquote { font-size: 13px; margin-top: -4px; }
.langs { display: flex; flex-wrap: wrap; gap: 4px 14px; justify-content: flex-end; margin-bottom: 12px; font-size: 13px; }
.langs a { color: var(--dim); }
.langs a.here { color: var(--text); font-weight: 600; }
footer { margin-top: 40px; padding-top: 12px; border-top: 1px solid var(--line); color: var(--dim); font-size: 14px; }
@media (max-width: 760px) {
  .layout { display: block; }
  nav { width: auto; border-right: none; border-bottom: 1px solid var(--line); position: static; height: auto; }
  nav ul.toc { display: none; }
  main { padding: 16px; }
}
"""

SEARCH_JS = """
// On a Mac, the shortcuts in the page as the Mac shows them (as the program does: Ctrl+Shift+S is \u21e7\u2318S).
(function () {
  if (!/Mac|iPhone|iPad/.test(navigator.platform || navigator.userAgent)) return;
  var keys = {Backspace: "\u232b", Plus: "+", Minus: "-", Del: "\u2326", Tab: "\u21e5", Enter: "\u21a9", Esc: "\u238b",
              Home: "\u2196", End: "\u2198", PgUp: "\u21de", PgDn: "\u21df", Left: "\u2190", Right: "\u2192", Up: "\u2191",
              Down: "\u2193", Space: "Space"};
  var re = /(^|[^A-Za-z0-9])((?:(?:Ctrl|Cmd|Shift|Alt)\\+)+)(Backspace|Plus|Minus|Del|Tab|Enter|Esc|Home|End|PgUp|PgDn|Left|Right|Up|Down|Space|click|wheel|drag|arrows|F\\d+|[^\\s])/g;
  function mac(text) {
    return text.replace(re, function (all, before, mods, key) {
      var m = (/Alt\\+/.test(mods) ? "\u2325" : "") + (/Shift\\+/.test(mods) ? "\u21e7" : "") + (/(Ctrl|Cmd)\\+/.test(mods) ? "\u2318" : "");
      var k = keys[key] || (/^(click|wheel|drag|arrows)$/.test(key) ? "-" + key : key.length == 1 ? key.toUpperCase() : key);
      return before + m + k;
    });
  }
  var main = document.querySelector("main");
  if (!main) return;
  var walk = document.createTreeWalker(main, NodeFilter.SHOW_TEXT), n;
  while ((n = walk.nextNode())) if (/(Ctrl|Cmd|Shift|Alt)\\+/.test(n.nodeValue)) n.nodeValue = mac(n.nodeValue);
})();
// The page's index in the side bar (the headings of the page under its name): the heading that shows is marked, and
// its link stays in view in the side bar. A heading with headings under it has an arrow: a click shows or hides them.
// They are hidden at first; the groups that hold the marked heading open by themselves, and close again when the
// mark leaves them (not the ones that the reader opened).
(function () {
  var nav = document.querySelector("nav"), heads = document.querySelectorAll("main h2[id], main h3[id]"), on = null;
  if (!nav || !heads.length) return;
  var auto = [];  // the groups that the mark opened
  function setOpen(li, open) {
    li.classList.toggle("open", open);
    var b = li.querySelector(":scope > .tw");
    if (b) b.setAttribute("aria-expanded", open ? "true" : "false");
  }
  nav.addEventListener("click", function (e) {
    var b = e.target.closest ? e.target.closest("ul.toc .tw") : null;
    if (!b) return;
    var li = b.parentNode, open = !li.classList.contains("open");
    setOpen(li, open);
    li.dataset.user = open ? "1" : "";
    var k = auto.indexOf(li);
    if (k >= 0) auto.splice(k, 1);
  });
  function follow(a) {
    var keep = [];
    for (var li = a ? a.parentNode.parentNode.closest("li.has") : null; li; li = li.parentNode.closest("li.has")) {
      if (!nav.contains(li) || !li.closest("ul.toc")) break;
      keep.push(li);
      if (!li.classList.contains("open")) { setOpen(li, true); auto.push(li); }
    }
    auto = auto.filter(function (li) {
      if (keep.indexOf(li) >= 0) return true;
      if (!li.dataset.user) setOpen(li, false);
      return false;
    });
  }
  function mark() {
    var id = null;
    for (var i = 0; i < heads.length; i++) {
      if (heads[i].getBoundingClientRect().top > 80) break;
      id = heads[i].id;
    }
    var a = id ? nav.querySelector('ul.toc a[href="#' + id + '"]') : null;
    if (a === on) return;
    // The side bar stays still: the link that was marked keeps its place on the screen while groups open and close
    // above it; then the side bar moves only as far as the new mark needs to be in view.
    var keep = on && on.offsetParent ? on : null, y = keep ? keep.getBoundingClientRect().top : 0;
    if (on) on.classList.remove("on");
    on = a;
    follow(a);
    if (keep && keep.offsetParent) nav.scrollTop += keep.getBoundingClientRect().top - y;
    if (!a) return;
    a.classList.add("on");
    var r = a.getBoundingClientRect(), n = nav.getBoundingClientRect();
    if (r.top < n.top + 8) nav.scrollTop -= n.top + 8 - r.top;
    else if (r.bottom > n.bottom - 8) nav.scrollTop += r.bottom - (n.bottom - 8);
  }
  // A link to another page loads it: the side bar keeps its place. A click in the side bar keeps the row of the new
  // page where the clicked link was; another link keeps the side bar's scroll.
  try {
    var saved = JSON.parse(sessionStorage.getItem("helpNav") || "null");
    sessionStorage.removeItem("helpNav");
    if (saved) {
      var here = nav.querySelector("a.here");
      if (saved.y !== null && here) nav.scrollTop += here.getBoundingClientRect().top - nav.getBoundingClientRect().top - saved.y;
      else nav.scrollTop = saved.top;
    }
  } catch (e) {}
  document.addEventListener("click", function (e) {
    var l = e.target.closest ? e.target.closest("a[href]") : null;
    if (!l || l.getAttribute("href").charAt(0) == "#" || !/\\.html(#|$)/.test(l.getAttribute("href"))) return;
    var inNav = nav.contains(l);
    try {
      sessionStorage.setItem("helpNav", JSON.stringify({top: nav.scrollTop,
        y: inNav ? l.getBoundingClientRect().top - nav.getBoundingClientRect().top : null}));
    } catch (e2) {}
  });
  window.addEventListener("scroll", mark, {passive: true});
  mark();
})();
(function () {
  var box = document.getElementById("search"), list = document.getElementById("pages"), pages = list.innerHTML;
  var index = null;
  function words(q) { return (q.toLowerCase().match(/[a-z0-9\\u0080-\\uffff]+/g) || []); }
  function has(text, ws) { for (var i = 0; i < ws.length; i++) if (text.indexOf(ws[i]) < 0) return false; return true; }
  function show() {
    var ws = words(box.value);
    if (!ws.length || !index) { list.innerHTML = pages; return; }
    var first = [], then = [];
    index.forEach(function (p) {
      p.sections.forEach(function (s) {
        var title = s.title.toLowerCase(), inTitle = has(title, ws) || (s.level == 1 && has(p.title.toLowerCase(), ws));
        if (!inTitle && !has(title + " " + s.text.toLowerCase() + " " + p.title.toLowerCase(), ws)) return;
        var href = p.name + ".html" + (s.level == 1 ? "" : "#" + s.id);
        (inTitle ? first : then).push('<li><a href="' + href + '">' + s.title.replace(/</g, "&lt;") + '</a><span class="in">' +
                                      p.title.replace(/</g, "&lt;") + "</span></li>");
      });
    });
    var all = first.concat(then).slice(0, 50);
    list.innerHTML = all.length ? all.join("") : '<li><span class="in">' + list.getAttribute("data-none").replace(/</g, "&lt;") + '</span></li>';
  }
  box.addEventListener("input", function () {
    if (index) return show();
    fetch("search.json").then(function (r) { return r.json(); }).then(function (j) { index = j; show(); });
  });
})();
"""


def toc_tree(sections):
    """The side bar's index of a page: nested lists by the sections' depth (2, 3, 4)."""
    out, k = [], 0

    def items(depth):
        nonlocal k
        parts = []
        while k < len(sections) and sections[k][4] >= depth:
            s = sections[k]
            k += 1
            if s[4] > depth:  # (a deeper heading with no parent: shown at this depth)
                s = s[:4] + [depth]
            kids = items(depth + 1) if k < len(sections) and sections[k][4] > depth else ""
            link = '<a href="#%s">%s</a>' % (html.escape(s[0]), html.escape(s[1]))
            if kids:
                parts.append('<li class="d%d has"><button class="tw" type="button" aria-expanded="false" aria-label="Show or hide">'
                             '</button>%s<ul>%s</ul></li>' % (depth, link, kids))
            else:
                parts.append('<li class="d%d">%s</li>' % (depth, link))
        return "".join(parts)

    while k < len(sections):
        out.append(items(min(s[4] for s in sections[k:])))
    return "".join(out)


def index_groups(pages):
    """The index's groups: {the first page of each group: the group's heading}. A group is an <h2> of the index and the
    pages that it links to up to the next <h2>. A group of one page with the same name as its heading has no heading."""
    body = pages["index"].html
    groups, seen, title, members = {}, set(), None, []

    def close():
        if title and members and not (len(members) == 1 and pages[members[0]].title == title):
            groups[members[0]] = title

    for m in re.finditer(r'<h2[^>]*>(.*?)</h2>|href="([A-Za-z0-9_-]+)\.html', body, re.S):
        if m.group(1) is not None:
            close()
            title, members = html.unescape(re.sub(r"<[^>]+>", "", m.group(1))).strip(), []
        elif m.group(2) in pages and m.group(2) != "index" and m.group(2) not in seen:
            seen.add(m.group(2))
            members.append(m.group(2))
    close()
    return groups


def write_site(pages, order, folder, lang="en", words=None, english=None):
    """The web pages in a language: `words` its table (for the pages' own parts), `english` the English pages (the
    program finds a part of its window by the English heading: "en" in pages.json)."""
    def word(text):
        return html.escape((words or {}).get(text, text))

    top = "" if lang == "en" else "../"
    os.makedirs(folder, exist_ok=True)
    if lang == "en":  # (the other languages' pages use the same two files)
        with open(os.path.join(folder, "style.css"), "w", encoding="utf-8", newline="\n") as fh:
            fh.write(CSS.lstrip())
        with open(os.path.join(folder, "search.js"), "w", encoding="utf-8", newline="\n") as fh:
            fh.write(SEARCH_JS.lstrip())
    index = [{"name": n, "title": pages[n].title,
              "sections": [{"id": s[0], "title": s[1], "level": s[2], "depth": s[4], "text": " ".join(" ".join(s[3]).split())}
                           for s in pages[n].sections]}
             for n in order]
    with open(os.path.join(folder, "search.json"), "w", encoding="utf-8", newline="\n") as fh:
        json.dump(index, fh, ensure_ascii=False, separators=(",", ":"))
    # The pages for the program (pages.json): it loads them from here, so that its help is the web's (the pages built
    # into it are for when it has no network). Format 1: the pages in their order (the index first), each with its body.
    if english:
        for entry in index:
            for s, e in zip(entry["sections"], english[entry["name"]].sections):
                if s["title"] != e[1]:
                    s["en"] = e[1]
    bundle = {"format": 1, "stamp": pages_stamp(), "pages": [dict(entry, html=pages[entry["name"]].html) for entry in index]}
    with open(os.path.join(folder, "pages.json"), "w", encoding="utf-8", newline="\n") as fh:
        json.dump(bundle, fh, ensure_ascii=False, separators=(",", ":"))
    for name in order:
        p = pages[name]
        # The side bar: the pages; under this page's name, its index (its h2 and h3 headings: a click goes there), a
        # tree by the headings' depth. A heading with headings under it has an arrow that shows or hides them (closed at
        # first; the script opens the one that has the heading in view).
        toc = toc_tree([s for s in p.sections if s[2] in (2, 3)])
        toc = '<ul class="toc">%s</ul>' % toc if toc else ""
        groups = index_groups(pages)
        nav = "".join(('<li class="group">%s</li>' % html.escape(groups[n], quote=False) if n in groups else "") +
                      '<li><a href="%s.html"%s>%s</a>%s</li>' % (n, ' class="here"' if n == name else "", html.escape(pages[n].title),
                                                               toc if n == name else "")
                      for n in order if n != "index")
        if name == "index" and toc:
            nav = '<li><a href="index.html" class="here">%s</a>%s</li>' % (html.escape(p.title), toc) + nav
        issue = REPO + "/issues/new?title=" + re.sub(r"[^A-Za-z0-9._~-]", lambda m: "%%%02X" % ord(m.group(0)) if ord(m.group(0)) < 128 else
                                                     "".join("%%%02X" % b for b in m.group(0).encode("utf-8")), "Help page: " + (english or pages)[name].title)
        langs = "".join('<a href="%s%s%s.html" lang="%s"%s>%s</a>' % (top, "" if c == "en" else c + "/", name, c,
                                                                   ' class="here"' if c == lang else "", LANGUAGES[c]) for c in LANGUAGES)
        page = ("<!doctype html>\n<html lang=\"%s\">\n<head>\n<meta charset=\"utf-8\">\n"
                "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
                "<title>%s - %s</title>\n<link rel=\"stylesheet\" href=\"%sstyle.css\">\n</head>\n<body>\n"
                "<div class=\"layout\">\n<nav>\n<a class=\"home\" href=\"index.html\">%s</a>\n"
                "<input id=\"search\" type=\"search\" placeholder=\"%s\" aria-label=\"%s\">\n"
                "<ul id=\"pages\" data-none=\"%s\">%s</ul>\n</nav>\n<main>\n<div class=\"langs\">%s</div>\n%s<footer><a href=\"%s\">%s</a> &middot; "
                "<a href=\"%s\">%s</a></footer>\n</main>\n</div>\n<script src=\"%ssearch.js\"></script>\n</body>\n</html>\n"
                % (lang, html.escape(p.title), word("StarDraft 2 help"), top, word("StarDraft 2 help"), word("Search the help"),
                   word("Search the help"), word("No pages have these words"), nav, langs, p.html, html.escape(issue),
                   word("Send feedback about this page"), REPO, word("StarDraft 2 on GitHub"), top))
        with open(os.path.join(folder, name + ".html"), "w", encoding="utf-8", newline="\n") as fh:
            fh.write(page)


def convert_files(paths):
    """--convert: each old Markdown page becomes website/help/<page>.html, and the .md is removed."""
    problems = []
    for path in paths:
        name = os.path.splitext(os.path.basename(path))[0]
        if not path.endswith(".md") or not os.path.isfile(path) or not re.match(r"^[a-z0-9-]+$", name):
            problems.append("%s: not a Markdown page (docs/help/<page>.md)" % path)
            continue
        p = Page(name, os.path.abspath(path))
        with open(path, encoding="utf-8") as fh:
            convert(p, fh.read().splitlines(), problems)
        out = os.path.join(HELP, name + ".html")
        with open(out, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(p.html)
        os.remove(path)
        print("help: %s -> %s" % (path, os.path.relpath(out, ROOT).replace("\\", "/")))
    for p in problems:
        print("help: " + p, file=sys.stderr)
    return 1 if problems else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--check", action="store_true", help="only the checks")
    ap.add_argument("--convert", nargs="+", metavar="PAGE.md", help="make old Markdown pages HTML pages (website/help)")
    ap.add_argument("--cpp", help="the C++ source for the program")
    ap.add_argument("--todo", metavar="PAGE", help="the texts of a page that have no translation")
    ap.add_argument("--site", help="the folder for the web pages")
    ap.add_argument("--since-1.0", dest="since10", action="store_true", help="with the parts about the features of 1.0")
    a = ap.parse_args()
    if a.convert and convert_files(a.convert):
        return 1
    problems = []
    check(read_pages(problems, not a.since10), problems)  # (the other pages: with the parts about 1.0, or without them)
    pages = read_pages(problems, a.since10)
    order = check(pages, problems)
    for p in pages.values():  # (the note under each page's title: in the program and on the web)
        p.html = p.html.replace("</h1>\n", "</h1>\n" + WIP_NOTE, 1)
    tables = read_translations(problems)
    if problems:
        problems = list(dict.fromkeys(problems))
        for p in problems:
            print("help: " + p, file=sys.stderr)
        print("help: %d problems" % len(problems), file=sys.stderr)
        return 1
    if a.todo:
        for t in page_texts(pages[a.todo]):
            if any(t not in table for table in tables.values()):
                print(t)
        return 0
    if a.cpp:
        write_cpp(pages, order, a.cpp)
    if a.site:
        write_site(pages, order, a.site)
        for code, table in tables.items():
            write_site(translated(pages, table, problems), order, os.path.join(a.site, code), code, table, pages)
    for p in pages.values():
        if p.path.endswith(".md"):
            rel = os.path.relpath(p.path, ROOT).replace("\\", "/")
            print("help: note: %s is an old Markdown page: python -I tools/help_build.py --convert %s" % (rel, rel))
    print("help: %d pages, %d links, no problems" % (len(order), sum(len(p.links) for p in pages.values())))
    texts = {t for p in pages.values() for t in page_texts(p)}
    print("help: translated: " + ", ".join("%s %d%%" % (code, 100 * len(texts & table.keys()) // len(texts)) for code, table in tables.items()))
    return 0


if __name__ == "__main__":
    sys.exit(main())

"""The rules for new commits: no commit is signed as Claude, and the private names below are in no commit and no source.

usage: python3 -I tools/ci/commit_rules.py [<range>]      default: origin/master..HEAD (before a push)

For each commit of the range made after SINCE:
  - its author and committer are not Claude, and its message has no Co-Authored-By or Claude-Session line of Claude,
    no "Generated with Claude Code" and no claude/ branch name (a merge commit names its branch);
  - no private name is in its author, committer, message, changed paths or added lines. The names are here only as
    hashes, so that this file does not have them.
And the commits that were rewritten on master (from REWRITTEN on) are not in the range's end again: a merge of a branch
that still has them would bring them back.
.github/workflows/commit-rules.yml runs it on each push. Exits with 1 when a commit breaks a rule. Fix a commit before
its push: git commit --amend --reset-author, or an interactive rebase.
"""

import hashlib
import re
import subprocess
import sys

SINCE = 1798513800  # 2026-12-29 03:10 UTC: older commits are not checked (what is on GitHub is not rewritten)
REWRITTEN = "f07dfcadbc370609948ea23dd6f752d76fcfe37c"  # (2026-12-29: master has fee7466ad for it)
NAMES = {5: {"7abcb0652773587d24adecc70ae679ef2b7f3ccfb33b4c58f08d64401dd1c31b"},  # (length: SHA-256, small letters)
         7: {"e79c3c5a7576615cb33d16ff3da7b159a9aae26152fcb8d8e2840e6310b5a593"}}
SIGNED = [(re.compile(r"^\s*co-authored-by:.*(claude|anthropic)", re.I | re.M), "a Co-Authored-By line of Claude"),
          (re.compile(r"^\s*claude-session:", re.I | re.M), "a Claude-Session line"),
          (re.compile(r"generated (with|by) \[?claude", re.I), "\"Generated with Claude Code\""),
          (re.compile(r"(?<![.\w])claude/[\w-]"), "a claude/ branch name")]
seen = {}


def git(*args):
    r = subprocess.run(["git", *args], capture_output=True)
    if r.returncode:
        sys.exit(f"git {' '.join(args)}: {r.stderr.decode('utf-8', 'replace').strip()}")
    return r.stdout.decode("utf-8", "replace")


def has_name(text):
    for word in set(re.findall(r"[a-z]{5,}", text.lower())):
        if word not in seen:
            seen[word] = any(hashlib.sha256(word[i:i + n].encode()).hexdigest() in hashes
                             for n, hashes in NAMES.items() for i in range(len(word) - n + 1))
        if seen[word]:
            return True
    return False


def problems(sha):
    author, committer, message = git("show", "-s", "--format=%an <%ae>%x00%cn <%ce>%x00%B", sha).split("\0", 2)
    out = []
    for who, what in ((author, "author"), (committer, "committer")):
        if re.search(r"claude|anthropic", who, re.I):
            out.append(f"the {what} is Claude")
        if has_name(who):
            out.append(f"a private name in the {what}")
    out += [f"{what} in the message" for pattern, what in SIGNED if pattern.search(message)]
    if has_name(message):
        out.append("a private name in the message")
    path = "?"
    # (a merge: only what differs from all its parents; its other changes are in their own commits)
    for line in git("show", "--format=", "--cc", "--unified=0", "--no-color", "--no-ext-diff", sha).splitlines():
        if line.startswith("diff --"):
            path = line.split(" ", 2)[2]
            if has_name(path):
                out.append("a private name in a file's name")
        elif line.startswith("+") and not line.startswith("+++") and has_name(line):
            out.append(f"a private name in an added line of {path.split(' b/')[-1]}")
    return list(dict.fromkeys(out))


def main():
    commits = git("log", "--format=%H %ct", *(sys.argv[1:] or ["origin/master..HEAD"])).split("\n")
    commits = [c.split()[0] for c in commits if c and int(c.split()[1]) >= SINCE]
    bad = 0
    end = (sys.argv[1] if len(sys.argv) > 1 else "HEAD").split("..")[-1] or "HEAD"
    if subprocess.run(["git", "merge-base", "--is-ancestor", REWRITTEN, end], capture_output=True).returncode == 0:
        bad += 1
        print(f"{end} has the old commit {REWRITTEN[:9]}: git rebase --onto origin/master <newest old commit> <branch>")
    for sha in commits:
        for p in problems(sha):
            bad += 1
            print(f"{sha[:9]}: {p}")
    print(f"commit_rules: {len(commits)} commits, {bad} problems")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())

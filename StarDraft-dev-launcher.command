#!/bin/bash
# For developers (macOS): the newest StarDraft from this checkout, with one double-click. It takes the newest commits of
# master, builds what changed and starts StarDraft (docs/dev/DEVELOPING.md). The first time it sets up the build.
# Not a part of a release. The same steps as StarDraft-dev-launcher.exe on Windows (apps/latest/update.h); bash 3.2.
# Arguments (a map or a project) go to StarDraft.

# A path in the arguments is from the caller's folder: make it whole before the cd.
args=()
for a in "$@"; do
    case "$a" in
        /*) ;;
        *) [ -e "$a" ] && a="$PWD/$a" ;;
    esac
    args+=("$a")
done

cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
root=$(pwd -P)
app="$root/build/stardraft.app"
log="$root/build/dev-build.log"
export PATH="$PATH:/opt/homebrew/bin:/usr/local/bin:/Applications/CMake.app/Contents/bin"
export GIT_TERMINAL_PROMPT=0  # (no question for a password)

say() { printf '%s\n' "$*"; }
fail() { say "$*"; exit 1; }
ask() {  # yes only with y
    local answer
    printf '\n%s [y/N] ' "$*"
    read -r answer || return 1
    case "$answer" in [yY]*) return 0 ;; esac
    return 1
}
# A problem with the checkout: y goes on with what is here, discard makes the checkout GitHub's master, all else stops.
ask_checkout() {
    local answer
    printf '\n%s\n' "$*"
    say "  y        build what is here"
    say "  discard  discard local changes: the checkout becomes master as it is on GitHub."
    say "           Git keeps your changes in a stash and your commits in a branch"
    printf '[y/discard/N] '
    read -r answer || exit 1
    case "$answer" in
        [yY]|[yY][eE][sS]) ;;
        discard) discard_all || fail "Could not discard local changes" ;;
        *) exit 1 ;;
    esac
}
commits() { [ "$1" = 1 ] && printf '1 commit' || printf '%s commits' "$1"; }
quiet_git() { git -c gc.auto=0 -c maintenance.auto=false "$@"; }
shown_git() { say "> git $*"; quiet_git "$@"; }  # (with the command and what Git writes)
# Nothing is lost: changed and new files go into a stash, commits that no other branch has into a branch.
discard_all() {
    local on from=HEAD kept
    kept="before-discard-$(date +%Y%m%d-%H%M%S)"
    shown_git fetch --progress origin master  # (no connection: the master of the last time)
    on=$(git rev-parse --abbrev-ref HEAD) || return 1
    case "$on" in master|HEAD) ;; *) from=refs/heads/master ;; esac
    if git rev-parse -q --verify $from >/dev/null && ! git merge-base --is-ancestor $from origin/master; then
        shown_git branch "$kept" $from || return 1
        say "The commits are in the branch $kept"
    fi
    if [ -n "$(git status --porcelain)" ]; then
        shown_git stash push --include-untracked -m "Before discard" || return 1
        say "To get the files back: git stash pop"
    fi
    shown_git checkout --no-track -B master origin/master || return 1
    say "Discarded local changes"
}

start() {
    [ -x "$app/Contents/MacOS/stardraft" ] || fail "No build of StarDraft is in $root/build"
    say "Starting StarDraft"
    # (-n: a StarDraft that is open stays, with its maps; without it, macOS only shows that older one)
    if [ ${#args[@]} -gt 0 ]; then open -n "$app" --args "${args[@]}"; else open -n "$app"; fi
    exit
}

# Another build in this build folder: two at once would write the same files.
other_build() { lsof -a -c ninja -c make -d cwd -Fn 2>/dev/null | grep -qxF "n$root/build"; }

for t in git cmake; do
    command -v $t >/dev/null || fail "$t is not installed, or not in PATH. See docs/dev/DEVELOPING.md."
done
xcode-select -p >/dev/null 2>&1 || fail "Xcode's command line tools are not installed: run xcode-select --install"

# --- The newest commits of master, with a merge when the checkout has commits of its own (merge-tree tries it with no file
# touched, so a conflict (1) leaves the checkout as it was; a git before 2.38 has no such merge-tree: the merge is the try)
merging() { git rev-parse -q --verify MERGE_HEAD >/dev/null 2>&1; }
conflict() {
    out=$(quiet_git merge-tree --write-tree --name-only --no-messages HEAD origin/master 2>&1)
    [ $? = 1 ]
}
merge_master() {
    local before=0
    merging && before=1  # (the user's own merge that is not done: it stays)
    say "> git merge origin/master"
    out=$(quiet_git merge --no-edit --quiet -m "Merge the newest master" origin/master 2>&1) && return 0
    [ $before = 0 ] && merging && quiet_git merge --abort >/dev/null 2>&1  # (a conflict, a hook or a signature stopped it)
    return 1
}
say "Checking master..."
branch=$(git rev-parse --abbrev-ref HEAD 2>/dev/null)
if [ -z "$branch" ]; then
    say "Git did not answer: the version is not checked"
elif [ "$branch" != master ]; then
    [ "$branch" = HEAD ] && on="no branch" || on="$branch"
    ask_checkout "The checkout is on $on, not on master. Build and start it anyway?"
elif ! shown_git -c http.lowSpeedLimit=1000 -c http.lowSpeedTime=10 fetch --progress origin master; then
    say "Could not reach GitHub: the newest commits are not checked"
else
    behind=$(git rev-list --count HEAD..origin/master)
    ahead=$(git rev-list --count origin/master..HEAD)
    if [ "$behind" != 0 ]; then
        say "Newer on GitHub: $(commits "$behind")"
        git --no-pager log --no-merges --max-count=20 --format="  %h %s" HEAD..origin/master
    fi
    if [ "$behind" = 0 ]; then
        say "On master, up to date"
    elif [ "$ahead" != 0 ] && conflict; then
        say "The newer commits on GitHub ($behind) and the commits that only this checkout has ($ahead) change the same lines:"
        say "$out" | tail -n +2
        ask_checkout "Nothing was merged. Build and start what is here?"
    elif [ "$ahead" != 0 ] && merge_master; then
        say "Merged $(commits "$behind")"
    elif [ "$ahead" = 0 ] && out=$(quiet_git merge --ff-only --quiet origin/master 2>&1); then
        say "Pulled $(commits "$behind")"
    else
        say "Could not pull $(commits "$behind"):"
        say "$out"
        ask_checkout "Build and start what is here?"
    fi
fi

# --- The build: only what changed
if other_build; then
    say "Waiting for another build..."
    while other_build; do sleep 1; done
fi
code=0
if [ ! -f build/CMakeCache.txt ]; then
    say "Setting up the build. The first time, this downloads the libraries and takes some minutes."
    generator=()
    command -v ninja >/dev/null && generator=(-G Ninja)
    mkdir -p build
    say "> cmake -S . -B build"
    cmake -S . -B build -DFETCHCONTENT_QUIET=OFF ${generator[@]+"${generator[@]}"} -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 2>&1 | tee "$log"
    code=${PIPESTATUS[0]}
    # (a setup that stopped leaves a cache: the next start would take it as done)
    [ "$code" = 0 ] || rm -f build/CMakeCache.txt
fi
if [ "$code" = 0 ]; then
    say "Building..."
    began=$SECONDS
    say "> cmake --build build --target stardraft_editor"
    cmake --build build --config Release --target stardraft_editor --parallel "$(sysctl -n hw.ncpu)" 2>&1 | tee "$log"
    code=${PIPESTATUS[0]}
    [ "$code" = 0 ] && say "Built in $((SECONDS - began)) s"
fi
if [ "$code" != 0 ]; then
    say ""
    say "The build failed."
    grep -m 1 -E "error:|CMake Error" "$log"
    say "The log: $log"
    [ -x "$app/Contents/MacOS/stardraft" ] || exit 1
    ask "Start the last build?" || exit 1
fi
start

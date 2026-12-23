#!/bin/bash
# The version name of a CI build (-DSTARDRAFT_VERSION_NAME), or nothing (then the build keeps the version of
# CMakeLists.txt). A release tag's build (v0.5.0.1, v0.6.0-preview.1): the tag's version. A push of a commit that has a
# release tag on GitHub (release.py publish pushes master and the tag together; a preview: push the branch and the tag
# together): that tag's version, so that this run's files are the release's files and the tag's run
# (.github/workflows/release.yml) takes them as they are. A push to release-check/<version> (release.py publish's
# preflight): that version, so the tag's run takes the preflight's Windows files and builds nothing again. A commit with
# no tag, a pull request, a run by hand: nothing.
#
# usage: bash tools/ci/version_name.sh   (in the checkout; reads GITHUB_REF, GITHUB_REF_NAME, GITHUB_EVENT_NAME, GITHUB_SHA)

set -euo pipefail
case "${GITHUB_REF:-}" in
    refs/tags/v*) echo "${GITHUB_REF_NAME#v}"; exit 0 ;;
esac
[ "${GITHUB_EVENT_NAME:-}" = push ] || exit 0
case "${GITHUB_REF:-}" in
    refs/heads/release-check/*)
        v="${GITHUB_REF#refs/heads/release-check/}"
        if echo "$v" | grep -qE '^[0-9]+(\.[0-9]+){1,3}(-preview\.[0-9]+)?$'; then echo "$v"; exit 0; fi ;;
esac
# The tags of this commit (an annotated tag's line ends in ^{}: its commit), release tags only.
# A network error stops the build: with no name, a release's build would be one that is not public, with the features
# that public builds do not have (docs/spec/shell.md SHL-150).
refs=""
for try in 1 2 3; do
    if refs=$(git ls-remote --tags origin 'v*'); then break; fi
    if [ "$try" = 3 ]; then echo "version_name.sh: cannot read the tags" >&2; exit 1; fi
    sleep 5
done
tags=$(echo "$refs" | awk -v sha="$GITHUB_SHA" '$1 == sha { t = $2; sub("^refs/tags/", "", t); sub("\\^\\{\\}$", "", t); print t }' |
       grep -E '^v[0-9]+(\.[0-9]+){1,3}(-(preview|alpha)\.[0-9]+)?$' | sort -u || true)
[ -n "$tags" ] || exit 0
# Two tags on one commit (a preview or a daily alpha, and then the release): the release's.
tag=$(echo "$tags" | grep -v -E -- '-(preview|alpha)\.' | tail -n 1 || true)
[ -n "$tag" ] || tag=$(echo "$tags" | sort -V | tail -n 1)
echo "${tag#v}"

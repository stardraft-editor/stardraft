#!/usr/bin/env bash
# Builds one of the plugins from its author's source, with no local paths in the file:
#   build.sh <a clone of the plugin's repository, at the commit in licence.txt>
# Needs Rust for x86_64-pc-windows-msvc. The .dll replaces the one beside this script.
set -e
here=$(cd "$(dirname "$0")" && pwd)
cd "$1"
name=$(basename "$PWD")
cfg=$(python -c "import json,sys; h,w=sys.argv[1:]; print('target.x86_64-pc-windows-msvc.rustflags='+json.dumps(['--remap-path-prefix='+h+'=home','--remap-path-prefix='+w+'=src','-Clink-arg=/PDBALTPATH:%_PDB%','-Clink-arg=/Brepro']))" "$(cygpath -w "$HOME")" "$(cygpath -w "$PWD")")
cargo build --release --locked --target x86_64-pc-windows-msvc --config "$cfg"
dll=target/x86_64-pc-windows-msvc/release/$name.dll
if grep -qai 'Users' "$dll"; then echo "$dll has a local path"; exit 1; fi
cp "$dll" "$here/$name.dll"

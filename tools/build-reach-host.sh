#!/usr/bin/env bash
# Build the pinned, PS5-patched Canary on an x86-64 Linux host.
# No game content is needed to build. Do not reset a development checkout here.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
cd "$root"
core="$root/.deps/xenia-canary"
build="$root/build/reach-host"
shader_build="$root/build/shader-tools"
jobs="${JOBS:-8}"
pin=$(python3 -c 'import json; print(json.load(open("deps.json"))["xenia_canary"]["revision"])')
if [[ ! -d "$core/.git" ]]; then
    python3 tools/prepare_canary.py
fi
[[ "$(git -C "$core" rev-parse HEAD)" == "$pin" ]] || {
    echo "Canary revision mismatch; inspect checkout before preparing it." >&2; exit 2;
}
git -C "$core" apply --reverse --check "$root/patches/canary/xbox360ps5.patch" || {
    echo "Expected PS5 patch is not applied; inspect checkout first." >&2; exit 2;
}
for tool in cmake ninja clang-18 clang++-18 ld.lld-18 git python3 glslangValidator; do
    command -v "$tool" >/dev/null || { echo "Missing tool: $tool" >&2; exit 2; }
done
# Canary's shader compiler requires canonicalize-ids. Build the optimizer
# from the pinned SPIRV-Tools submodule, not a floating system package.
spirv="$core/third_party/SPIRV-Tools"
headers="$spirv/external/spirv-headers"
headers_pin=$(python3 - "$spirv/DEPS" <<'PY'
import re
import sys
text = open(sys.argv[1], encoding="utf-8").read()
print(re.search(r"'spirv_headers_revision':\s*'([0-9a-f]{40})'", text).group(1))
PY
)
if [[ ! -e "$headers/.git" ]]; then
    git clone --filter=blob:none --no-checkout https://github.com/KhronosGroup/SPIRV-Headers.git "$headers"
    git -C "$headers" checkout --detach "$headers_pin"
fi
[[ "$(git -C "$headers" rev-parse HEAD)" == "$headers_pin" ]] || {
    echo "SPIRV-Headers revision mismatch" >&2; exit 2;
}
cmake -S "$spirv" -B "$shader_build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DSPIRV_SKIP_TESTS=ON -DSPIRV_SKIP_EXECUTABLES=OFF \
    -DCMAKE_C_COMPILER=clang-18 -DCMAKE_CXX_COMPILER=clang++-18
cmake --build "$shader_build" --target spirv-opt spirv-dis -j "$jobs"
export PATH="$shader_build/tools:$PATH"
mkdir -p "$build"
# Canary's xenia-build.py normally generates this header.
python3 - "$build/version.h" "$pin" <<'PY'
from pathlib import Path
import sys
p = Path(sys.argv[1])
pin = sys.argv[2]
content = (
    "#ifndef GENERATED_VERSION_H_\n#define GENERATED_VERSION_H_\n"
    '#define XE_BUILD_BRANCH "canary_experimental"\n'
    f'#define XE_BUILD_COMMIT "{pin}"\n'
    f'#define XE_BUILD_COMMIT_SHORT "{pin[:7]}"\n'
    "#define XE_BUILD_DATE __DATE__\n#endif\n"
)
if not p.exists() or p.read_text() != content:
    p.write_text(content)
PY
cmake -S canary -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=clang-18 -DCMAKE_CXX_COMPILER=clang++-18
cmake --build "$build" --target xbox360ps5-runner -j "$jobs"
test -x "$build/xbox360ps5-runner"
sha256sum "$build/xbox360ps5-runner"

#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
INPUT="$(cd "${1:?usage: bash restore_and_build.sh ARCHIVE_DIRECTORY [WORK_DIRECTORY]}" && pwd)"
WORK="${2:-$ROOT/recovered_environment}"
mkdir -p "$WORK"
WORK="$(cd "$WORK" && pwd)"
(cd "$INPUT"; sha256sum -c "$ROOT/sdk/SDK_INPUT_SHA256.txt")
# Original archives only. The v6.1.1 archive is a Git object/submodule snapshot,
# not the build version. Recreate the exact previously qualified build state.
unzip -q "$INPUT/esp-idf-v6.1.1.zip" -d "$WORK"
tar -xJf "$INPUT/riscv32-esp-elf-15.2.0_20251204-x86_64-linux-gnu.tar.xz" -C "$WORK"
unzip -q "$INPUT/MYY_S31_Python_Wheelhouse_cp313_x86_64.zip" -d "$WORK/wheelhouse"
export IDF_PATH="$WORK/esp-idf-v6.1.1"
git -C "$IDF_PATH" checkout -f fff9895c82d744c7237be8847347bdd1b07c6643
git -C "$IDF_PATH" submodule status > "$WORK/submodules.txt"
diff -u "$ROOT/build_reference/15127_submodules.log" "$WORK/submodules.txt"
git -C "$IDF_PATH" apply "$ROOT/sdk/idf-local.patch"
cp -a "$ROOT/sdk/untracked/." "$IDF_PATH/"
# The original offline wheelhouse requires Linux x86_64 + CPython 3.13.
if python3.13 -m venv "$WORK/venv"; then
    "$WORK/venv/bin/python" -m pip install --no-index "$WORK/wheelhouse/wheels/"*.whl
else
    command -v uv >/dev/null || { echo "Need ensurepip or uv for offline wheelhouse" >&2; exit 1; }
    python3.13 -m venv --without-pip "$WORK/venv"
    uv pip install --python "$WORK/venv/bin/python" --no-index "$WORK/wheelhouse/wheels/"*.whl
fi
export IDF_TOOLS_PATH="$WORK/idf_tools"
mkdir -p "$IDF_TOOLS_PATH"
cp "$WORK/wheelhouse/espidf.constraints.v6.1.txt" "$IDF_TOOLS_PATH/"
export IDF_PYTHON_ENV_PATH="$WORK/venv"
export PATH="$WORK/venv/bin:$WORK/riscv32-esp-elf/bin:$PATH"
export IDF_SKIP_CHECK_SUBMODULES=1 IDF_COMPONENT_MANAGER=0
"$WORK/venv/bin/python" "$ROOT/build_player.py"

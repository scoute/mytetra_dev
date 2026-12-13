#!/bin/sh
# Сборка tinyasr-cli: Rust-статик libtinyasr.a + наш C-враппер.
# Использование: build.sh [tinyasr-src-dir] [out-dir]
# По умолчанию сорцы берутся из стенда $TINYASR_SRC (или ../tinyasr-probe
# рядом), наружу кладётся out-dir/tinyasr-cli (один файл, без DLL).
# Крейт tinyasr — GPL-3.0-or-later (код и модели): собранный бинарник
# распространяется под GPL-3.0, в паке рядом обязан лежать LICENSE
# (см. README.md). Отдельный процесс — copyleft дальше не идёт.
# Нужны: cargo (stable) + gcc. Только POSIX sh.
set -e

SRC="${1:-${TINYASR_SRC:-}}"
OUT="${2:-out}"

if [ -z "$SRC" ]; then
    echo "tinyasr build: no source dir (arg or TINYASR_SRC)" >&2
    exit 1
fi

if [ ! -f "$SRC/Cargo.toml" ]; then
    echo "tinyasr build: no Cargo.toml in $SRC" >&2
    exit 1
fi

command -v cargo >/dev/null 2>&1 || {
    echo "tinyasr build: cargo not found" >&2
    exit 1
}

command -v gcc >/dev/null 2>&1 || {
    echo "tinyasr build: gcc not found" >&2
    exit 1
}

# Пин апстрима: сборка обязана быть воспроизводимой.
PIN="70ba462fabf7683f1da0252f8223a94396aca4f6"

if command -v git >/dev/null 2>&1 && [ -d "$SRC/.git" ]; then
    GOT="$(git -C "$SRC" rev-parse HEAD)"
    if [ "$GOT" != "$PIN" ]; then
        echo "tinyasr build: WARNING: $SRC at $GOT, expected $PIN" >&2
    fi
fi

cargo build --release --features c-api --manifest-path "$SRC/Cargo.toml"

LIB="$SRC/target/release/libtinyasr.a"

if [ ! -f "$LIB" ]; then
    echo "tinyasr build: no $LIB after cargo build" >&2
    exit 1
fi

HERE="$(dirname "$0")"
mkdir -p "$OUT"

# Враппер ищет tinyasr.h рядом с крейтом (include/) — наш исходник рядом.
gcc -O2 -o "$OUT/tinyasr-cli" "$HERE/tinycli.c" \
    -I"$SRC/include" "$LIB" -lm -lpthread

echo "tinyasr build: OK -> $OUT/tinyasr-cli"

#!/bin/sh
# Кросс-сборка tinyasr-cli.exe под Windows x64 (без MinGW и MSVC).
# Цепочка: cargo-xwin (MSVC CRT + WinSDK в юзерспейс) -> cargo build
# staticlib -> clang (COFF-объект) -> rust-lld (линк). DLL у exe
# только системные (ucrt/vcruntime140 — inbox в Windows 10+).
# Использование: build-win.sh [tinyasr-src-dir] [out-dir]
# Нужны: cargo + rustup target x86_64-pc-windows-msvc + clang.
# Проверено: Wine 11 + сверка с линуксовым выводом (feat/302).
set -e

SRC="${1:-${TINYASR_SRC:-}}"
OUT="${2:-out-win}"

if [ -z "$SRC" ]; then
    echo "tinyasr win build: no source dir (arg or TINYASR_SRC)" >&2
    exit 1
fi

command -v cargo >/dev/null 2>&1 || {
    echo "tinyasr win build: cargo not found" >&2
    exit 1
}

command -v clang >/dev/null 2>&1 || {
    echo "tinyasr win build: clang not found" >&2
    exit 1
}

# rust-lld из активного тулчейна (линкует COFF без MS link.exe)
RLLD="$(rustc --print sysroot)/lib/rustlib/x86_64-unknown-linux-gnu/bin/rust-lld"

if [ ! -x "$RLLD" ]; then
    echo "tinyasr win build: no $RLLD" >&2
    exit 1
fi

if ! rustup target list --installed 2>/dev/null | grep -q "x86_64-pc-windows-msvc"; then
    echo "tinyasr win build: rustup target add x86_64-pc-windows-msvc first" >&2
    exit 1
fi

XW="${XWIN_CACHE_DIR:-$HOME/.cache/cargo-xwin/xwin}"
CRT="$XW/crt"
SDKV="$(ls "$XW/sdk/include" 2>/dev/null | grep -E "^10\." | sort -V | tail -1)"

if [ -z "$SDKV" ] || [ ! -d "$CRT/include" ]; then
    echo "tinyasr win build: no xwin SDK in $XW (cargo xwin build once)" >&2
    exit 1
fi

SDKI="$XW/sdk/include/$SDKV"
HERE="$(dirname "$0")"
mkdir -p "$OUT"

cargo build --release --features c-api \
    --manifest-path "$SRC/Cargo.toml" \
    --target x86_64-pc-windows-msvc

LIB="$SRC/target/x86_64-pc-windows-msvc/release/tinyasr.lib"

if [ ! -f "$LIB" ]; then
    echo "tinyasr win build: no $LIB after cargo build" >&2
    exit 1
fi

clang --target=x86_64-pc-windows-msvc -O2 -D_CRT_SECURE_NO_WARNINGS \
    -c "$HERE/tinycli.c" -o "$OUT/tinycli.obj" \
    -I"$SRC/include" \
    -I"$CRT/include" \
    -I"$SDKI/ucrt" -I"$SDKI/shared" -I"$SDKI/um" -I"$SDKI/winrt"

# CRT только динамический (static libcmt дублирует символы libucrt):
# msvcrt/vcruntime/ucrt + системные (синхронизация, сокеты из std,
# ntdll/advapi32/bcrypt/userenv за std::env и рандом)
"$RLLD" -flavor link "/OUT:$OUT/tinyasr-cli.exe" "$OUT/tinycli.obj" "$LIB" \
    "/LIBPATH:$XW/sdk/lib/ucrt/x86_64" \
    "/LIBPATH:$XW/sdk/lib/um/x86_64" \
    "/LIBPATH:$CRT/lib/x86_64" \
    /SUBSYSTEM:CONSOLE /ENTRY:mainCRTStartup \
    /DEFAULTLIB:msvcrt /DEFAULTLIB:vcruntime /DEFAULTLIB:ucrt \
    /DEFAULTLIB:kernel32 /DEFAULTLIB:synchronization /DEFAULTLIB:ws2_32 \
    /DEFAULTLIB:ntdll /DEFAULTLIB:advapi32 /DEFAULTLIB:bcrypt \
    /DEFAULTLIB:userenv

echo "tinyasr win build: OK -> $OUT/tinyasr-cli.exe"

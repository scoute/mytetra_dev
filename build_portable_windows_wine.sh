#!/usr/bin/env bash
# Сборка портабельной версии MyTetra для Windows через Wine.
# Qt для Windows (mingw81_32) и тулчейн берутся из обычной Qt-установки,
# сборка идет вызовом windows-qmake и mingw32-make под Wine.
# Медленно (сам Wine нетороплив), зато без виртуалки.
#
# Для сборки на самой Windows-машине (быстрее, без Wine) рядом лежит
# build_portable_windows_native.sh - запускается из Git Bash.
#
# В поставке только бинари, DLL Qt и рантайма, плагины, qt.conf.
# Конфигов и данных НЕТ специально: при первом запуске диалог
# установки сам создаст conf.ini, базу и корзину. Привезенный
# conf.ini от другой версии приводил к незапуску с ручной чисткой.
# Ланчер не нужен: Windows ищет DLL рядом с exe сам.
#
# Использование:
#   ./build_portable_windows.sh            без параметров: исходники откуда
#                                          запущен скрипт, сборка из каталога
#                                          Qt Creator (если есть), Qt из него,
#                                          результат рядом в MyTetra-win-portable
#   ./build_portable_windows.sh --clean    очистить сборочный каталог
#   ./build_portable_windows.sh --jobs 2   потоки сборки (под Wine больше
#                                          4 обычно только хуже)
#   ./build_portable_windows.sh --portable-dir /путь/к/папке
#   ./build_portable_windows.sh --qt /путь/к/Qt-mingw81_32
#   ./build_portable_windows.sh --mingw /путь/к/mingw810_32
#   ./build_portable_windows.sh --src /путь/к/исходникам
#   ./build_portable_windows.sh --build-dir /путь/к/сборке
#   ./build_portable_windows.sh --no-build  только упаковать готовое
#   ./build_portable_windows.sh --strip / --no-strip
#   ./build_portable_windows.sh --map      link map рядом с бинарем
#                                          (по адресу падения найти функцию)
#   ./build_portable_windows.sh --smoke    тестовый запуск в offscreen под Wine
#
# WINEPREFIX пробрасывается как есть (по умолчанию ~/.wine).

set -euo pipefail

# --------------------------------------------------------------------------
# Хардкод параметров. Правьте под свою машину.
# --------------------------------------------------------------------------

# Qt для Windows: предсобранный mingw81_32
QT_SDK="/media/user/big_data/soft/windows/Qt_installed/5.15.2/mingw81_32"

# Тулчейн MinGW: разрядность обязана совпадать с Qt (32 бита).
# mingw810_32 это ровно тот gcc 8.1 (posix-seh), которым собран сам Qt
MINGW_DIR="/media/user/big_data/soft/windows/Qt_installed/Tools/mingw810_32"

# OpenSSL 1.1 32 бита для Qt 5.15 (https-качалки). Лежит в QtCreator:
# отдельный OpenSSL Toolkit в эту установку не ставился.
# Внимание: сейчас 32-битного OpenSSL в SDK нет (в mingw1310_64/opt
# только 64-битный, он не подходит) — будет предупреждение, https
# работать не будет, пока DLL не подложат в этот каталог
SSL_DIR="/media/user/big_data/soft/windows/Qt_installed/Tools/QtCreator/bin"

# Исходники: корень репозитория от места скрипта
SCRIPT_PATH="$(readlink -e "$0" 2>/dev/null || echo "$0")"
SOURCE_DIR="$(cd "$(dirname "${SCRIPT_PATH}")" && pwd)"

# Каталог сборки. Пусто значит автоопределение: каталог сборки
# Qt Creator (build/*/app/Makefile), самый свежий
BUILD_DIR=""
BUILD_DIR_EXPLICIT=0

# Папка результата. Пусто значит рядом с исходниками
PORTABLE_DIR=""
PORTABLE_DIR_EXPLICIT=0

JOBS="4"
CLEAN_BUILD=0
DO_BUILD=1
DO_STRIP=1
DO_MAP=0
DO_SMOKE=0

# AI-пак: источники по умолчанию — стенды разработчика (pack-шаги идут
# нативным башем, /media видны; под wine собирается только бинарь).
# Модели (.gguf/.onnx/.f32) общие с linux-стендами, виндовые бинари —
# в win-sidecar. Перекрывается опциями ниже
KASYA_PROBE="/media/user/m2data/mytetra-tmp-workspace/kasya-probe"
GIGAAM_PROBE="/media/user/m2data/mytetra-tmp-workspace/gigaam-probe"
LLAMA_DIR="/media/user/m2data/mytetra-tmp-workspace/win-sidecar/llama"
KASYA_GGUF=""
SHERPA_BIN="/media/user/m2data/mytetra-tmp-workspace/win-sidecar/sherpa/bin/sherpa-onnx-offline.exe"
MINGIT_DIR="/media/user/m2data/mytetra-tmp-workspace/win-sidecar/mingit"
FFMPEG_BIN="/media/user/m2data/mytetra-tmp-workspace/win-sidecar/ffmpeg/ffmpeg-9.1-essentials_build/bin/ffmpeg.exe"
TINYASR_PROBE="/media/user/m2data/mytetra-tmp-workspace/tinyasr-probe"
TINYASR_BIN="/media/user/m2data/mytetra-tmp-workspace/win-sidecar/tinyasr/tinyasr-cli.exe"

# --------------------------------------------------------------------------
# Разбор аргументов
# --------------------------------------------------------------------------

while [[ $# -gt 0 ]]; do
    case "$1" in
        --clean) CLEAN_BUILD=1; shift;;
        --jobs) JOBS="$2"; shift 2;;
        --portable-dir)
            PORTABLE_DIR="$2"
            PORTABLE_DIR_EXPLICIT=1
            shift 2
            ;;
        --qt) QT_SDK="$2"; shift 2;;
        --mingw) MINGW_DIR="$2"; shift 2;;
        --ssl) SSL_DIR="$2"; shift 2;;
        --src) SOURCE_DIR="$2"; shift 2;;
        --build-dir)
            BUILD_DIR="$2"
            BUILD_DIR_EXPLICIT=1
            shift 2
            ;;
        --no-build) DO_BUILD=0; shift;;
        --strip) DO_STRIP=1; shift;;
        --no-strip) DO_STRIP=0; shift;;
        --map) DO_MAP=1; shift;;
        --smoke) DO_SMOKE=1; shift;;
        --no-sidecars) WITH_SIDECARS=0; shift;;
        --with-sidecars) WITH_SIDECARS=1; shift;;
        --no-embed) WITH_EMBED=0; shift;;
        --with-gigaam) WITH_GIGAAM=1; shift;;
        --kasya-probe) KASYA_PROBE="$2"; shift 2;;
        --gigaam-probe) GIGAAM_PROBE="$2"; shift 2;;
        --llama-dir) LLAMA_DIR="$2"; shift 2;;
        --kasya-gguf) KASYA_GGUF="$2"; shift 2;;
        --sherpa-bin) SHERPA_BIN="$2"; shift 2;;
        --mingit-dir) MINGIT_DIR="$2"; shift 2;;
        --ffmpeg-bin) FFMPEG_BIN="$2"; shift 2;;
        --tinyasr-probe) TINYASR_PROBE="$2"; shift 2;;
        --tinyasr-bin) TINYASR_BIN="$2"; shift 2;;
        --help) sed -n '2,32p' "$0"; exit 0;;
        *) echo "Неизвестный аргумент: $1" >&2; exit 4;;
    esac
done

# --------------------------------------------------------------------------
# Проверки окружения
# --------------------------------------------------------------------------

if [[ ! -f "${SOURCE_DIR}/mytetra.pro" ]]; then
    echo "ОШИБКА: в SOURCE_DIR нет mytetra.pro: ${SOURCE_DIR}" >&2
    exit 2
fi

if [[ "${PORTABLE_DIR_EXPLICIT}" -eq 0 ]]; then
    PORTABLE_DIR="$(dirname "${SOURCE_DIR}")/MyTetra-win-portable"
fi

if ! command -v wine >/dev/null 2>&1; then
    echo "ОШИБКА: не найден wine" >&2
    exit 2
fi

# Каталог сборки: автоопределение по build/*/app/Makefile
if [[ -z "${BUILD_DIR}" ]]; then
    BUILD_DIR="$(find "${SOURCE_DIR}/build" -maxdepth 3 -name Makefile -path "*/app/*" -printf "%T@ %h\n" 2>/dev/null | sort -rn | head -1 | awk '{print $2}' | xargs -r dirname 2>/dev/null || true)"
    if [[ -n "${BUILD_DIR}" ]]; then
        echo "Каталог сборки Qt Creator: ${BUILD_DIR}"
    fi
fi

# Внимание: каталог сборки Qt Creator для Linux НЕ годится для
# windows-сборки (там linux-Макefайлы). Для Wine нужен отдельный
# каталог, иначе qmake/make перемешаются
if [[ -n "${BUILD_DIR}" && "${BUILD_DIR_EXPLICIT}" -eq 0 ]]; then
    echo "ПРЕДУПРЕЖДЕНИЕ: найден linux-каталог сборки, для Wine он не подходит" >&2
    echo "Укажите отдельный каталог опцией --build-dir" >&2
    BUILD_DIR=""
fi

if [[ -z "${BUILD_DIR}" ]]; then
    echo "ОШИБКА: каталог сборки не задан, укажите --build-dir" >&2
    exit 2
fi

QMAKE="${QT_SDK}/bin/qmake.exe"
MINGW_MAKE="${MINGW_DIR}/bin/mingw32-make.exe"

if [[ ! -f "${QMAKE}" ]]; then
    echo "ОШИБКА: нет qmake.exe: ${QMAKE}, проверьте --qt" >&2
    exit 2
fi

if [[ ! -f "${MINGW_MAKE}" ]]; then
    echo "ОШИБКА: нет mingw32-make.exe: ${MINGW_MAKE}, проверьте --mingw" >&2
    exit 2
fi

echo "Qt SDK:      ${QT_SDK}"
echo "MinGW:       ${MINGW_DIR}"
echo "Исходники:   ${SOURCE_DIR}"
echo "Сборка:      ${BUILD_DIR}"
echo "Результат:   ${PORTABLE_DIR}"
echo "Потоки:      ${JOBS}"
echo

# --------------------------------------------------------------------------
# Сборка под Wine
# --------------------------------------------------------------------------

to_winpath() {
    winepath -w "$1"
}

if [[ "${DO_BUILD}" -eq 1 ]]; then
    if [[ "${CLEAN_BUILD}" -eq 1 && -d "${BUILD_DIR}" ]]; then
        echo "Очищаю сборочный каталог"
        rm -rf "${BUILD_DIR}"
    fi

    mkdir -p "${BUILD_DIR}"
    cd "${BUILD_DIR}"

    # mimetex пишет объекты и бинарь в дерево исходников
    # (thirdParty/mimetex/build) даже при сборке вне исходников.
    # Там могут лежать ELF-артефакты от Linux-сборки: виндовый линкер
    # их не ест ("file not recognized"). Каталог в .gitignore, чистим
    echo "Очищаю артефакты mimetex в исходниках"
    rm -rf "${SOURCE_DIR}/thirdParty/mimetex/build"

    # Структуру каталогов Makefile mimetex сам не создает
    mkdir -p "${SOURCE_DIR}/thirdParty/mimetex/build/obj" \
             "${SOURCE_DIR}/thirdParty/mimetex/build/bin"

    # Штамп версии в win.rc из app/src/main.h (единственный источник).
    # Без FILEVERSION/CompanyName дефендер чаще ругается на безымянный
    # exe (Bearfoos ML). Идемпотентно: при совпадении версии содержимое
    # не меняется, git остается чистым
    {
        MAJ=$(sed -n 's/^#define APPLICATION_RELEASE_VERSION[[:space:]]*//p' "${SOURCE_DIR}/app/src/main.h" | awk '{print $1}')
        SUB=$(sed -n 's/^#define APPLICATION_RELEASE_SUBVERSION[[:space:]]*//p' "${SOURCE_DIR}/app/src/main.h" | awk '{print $1}')
        MIC=$(sed -n 's/^#define APPLICATION_RELEASE_MICROVERSION[[:space:]]*//p' "${SOURCE_DIR}/app/src/main.h" | awk '{print $1}')

        if [[ -z "${MAJ}" || -z "${SUB}" || -z "${MIC}" ]]; then
            echo "ОШИБКА: не прочиталась версия из app/src/main.h" >&2
            exit 1
        fi

        sed -i -E \
            -e "s/^(FILEVERSION )[0-9]+,[0-9]+,[0-9]+,[0-9]+/\1${MAJ},${SUB},${MIC},0/" \
            -e "s/^(PRODUCTVERSION )[0-9]+,[0-9]+,[0-9]+,[0-9]+/\1${MAJ},${SUB},${MIC},0/" \
            -e "s/^([[:space:]]+VALUE \"FileVersion\",[[:space:]]+\")[^\"]*\"/\1${MAJ}.${SUB}.${MIC}\"/" \
            -e "s/^([[:space:]]+VALUE \"ProductVersion\",[[:space:]]+\")[^\"]*\"/\1${MAJ}.${SUB}.${MIC}\"/" \
            "${SOURCE_DIR}/app/desktop/win.rc"

        echo "Версия в win.rc: ${MAJ}.${SUB}.${MIC}"
    }

    # Тулчейн виден windows-процессам через WINEPATH (аналог PATH
    # внутри Wine): нужен и qmake (проверка компилятора), и make
    export WINEPATH="${MINGW_DIR}/bin"

    # qmake под Wine: пути в windows-виде через winepath.
    # shadow-сборка вне исходников, как в Linux.
    # Портабл — всегда релиз (см. linux-скрипт: дефолт app.pro — дебаг).
    # --map: link map для разбора адресов падения (nm/addr2line).
    QMAKE_ARGS=(BUILD_TYPE=release "CONFIG+=release" "CONFIG-=debug")
    if [[ "${DO_MAP}" -eq 1 ]]; then
        QMAKE_ARGS+=("QMAKE_LFLAGS+=-Wl,-Map -Wl,link.map")
    fi
    wine "${QMAKE}" "$(to_winpath "${SOURCE_DIR}/mytetra.pro")" "${QMAKE_ARGS[@]}"

    # make с тулчейном в WINEPATH: так windows-процессы находят g++
    wine "${MINGW_MAKE}" -j"${JOBS}"
fi

# --------------------------------------------------------------------------
# Проверка результата сборки
# --------------------------------------------------------------------------

# Windows-qmake кладет бинари в app/release (или app/debug)
BUILT_DIR=""
for cand in "${BUILD_DIR}/app/release" "${BUILD_DIR}/app/debug" "${BUILD_DIR}/app/bin"; do
    if [[ -x "${cand}/mytetra.exe" ]]; then
        BUILT_DIR="${cand}"
        break
    fi
done

if [[ -z "${BUILT_DIR}" ]]; then
    echo "ОШИБКА: не собран mytetra.exe, смотрим в ${BUILD_DIR}/app" >&2
    exit 3
fi

echo "Бинари из: ${BUILT_DIR}"

# link.map кладется линкером рядом с местом линковки
if [[ "${DO_MAP}" -eq 1 ]]; then
    MAP_FILE="$(find "${BUILD_DIR}/app" -maxdepth 2 -name link.map 2>/dev/null | head -1)"
    if [[ -n "${MAP_FILE}" ]]; then
        echo "Link map: ${MAP_FILE}"
        cp "${MAP_FILE}" "${PORTABLE_DIR}/link.map"
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: link.map не создан" >&2
    fi
fi

# mimetex обязателен: без него молча не рисуются формулы в заметках
if [[ ! -f "${BUILT_DIR}/mimetex.exe" ]]; then
    echo "ОШИБКА: не собран mimetex.exe в ${BUILT_DIR}" >&2
    echo "Без него формулы в заметках не отрисуются." >&2
    exit 3
fi

# --------------------------------------------------------------------------
# Сборка результата в портабельную папку
# --------------------------------------------------------------------------

mkdir -p "${PORTABLE_DIR}"

# Старые бинари убираются. Конфиги и данные пользователя НЕ трогаются:
# их в поставке нет, а чужие удалять нельзя
rm -f "${PORTABLE_DIR}/mytetra.exe" "${PORTABLE_DIR}/mimetex.exe"

cp "${BUILT_DIR}/mytetra.exe" "${PORTABLE_DIR}/mytetra.exe"
cp "${BUILT_DIR}/mimetex.exe" "${PORTABLE_DIR}/mimetex.exe"

# Словари Hunspell: app.pro кладет их в app/bin/dicts сборочного
# каталога (см. fix/271), SpellChecker ищет их в dicts рядом с exe.
# Без них проверка орфографии молча выключена (см. fix/639):
# портабл без словарей собирается, но не проверяет
DICTS_SRC="${BUILD_DIR}/app/bin/dicts"
if [[ -d "${DICTS_SRC}" ]]; then
    mkdir -p "${PORTABLE_DIR}/dicts"
    cp "${DICTS_SRC}/"*.aff "${DICTS_SRC}/"*.dic "${PORTABLE_DIR}/dicts/"
else
    echo "ПРЕДУПРЕЖДЕНИЕ: нет каталога словарей ${DICTS_SRC}: орфография в портабле работать не будет" >&2
fi

STRIP_BIN="${MINGW_DIR}/bin/strip.exe"
if [[ "${DO_STRIP}" -eq 1 && -f "${STRIP_BIN}" ]]; then
    wine "${STRIP_BIN}" "$(to_winpath "${PORTABLE_DIR}/mytetra.exe")" \
                         "$(to_winpath "${PORTABLE_DIR}/mimetex.exe")"
fi

# --------------------------------------------------------------------------
# DLL Qt, рантайм MinGW, OpenSSL
# --------------------------------------------------------------------------

# Модули Qt строго по нуждам программы (транзитивный ldd для PE-файлов
# под Linux ненадежен, поэтому список явный; smoke-тест ловит недостачу).
# Qt5Multimedia здесь с голосовых заметок, Qt5Sql с FTS-индекса текстов,
# Qt5Concurrent с параллельного поиска (список обязан повторять QT
# в app/app.pro): без них exe не стартует вообще
QT_DLLS="Qt5Core Qt5Gui Qt5Widgets Qt5Network Qt5Xml Qt5PrintSupport Qt5Svg Qt5Multimedia Qt5Sql Qt5Concurrent"
MINGW_DLLS="libgcc_s_dw2-1 libstdc++-6 libwinpthread-1"

for dll in ${QT_DLLS}; do
    src="${QT_SDK}/bin/${dll}.dll"
    if [[ -f "${src}" ]]; then
        cp "${src}" "${PORTABLE_DIR}/"
    else
        echo "ОШИБКА: нет ${dll}.dll в ${QT_SDK}/bin" >&2
        exit 5
    fi
done

for dll in ${MINGW_DLLS}; do
    src="${MINGW_DIR}/bin/${dll}.dll"
    if [[ -f "${src}" ]]; then
        cp "${src}" "${PORTABLE_DIR}/"
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: нет ${dll}.dll в ${MINGW_DIR}/bin" >&2
    fi
done

# OpenSSL 1.1 для Qt 5.15: Qt грузит через LoadLibrary, в импортах
# mytetra.exe его не видно. Без этих DLL https-качалки не работают,
# программа при этом не падает (см. политику TLS в AGENTS.md).
# Источник: сначала SSL_DIR (опция --ssl), иначе вендорные копии
# из thirdParty/win32 (см. fix/575): на сборочной машине OpenSSL
# может не стоять вообще. Нет ни там, ни там - только предупреждение
SSL_SRC=""
if [[ -n "${SSL_DIR}" && -f "${SSL_DIR}/libssl-1_1.dll" && -f "${SSL_DIR}/libcrypto-1_1.dll" ]]; then
    SSL_SRC="${SSL_DIR}"
elif [[ -f "${SOURCE_DIR}/thirdParty/win32/libssl-1_1.dll" && -f "${SOURCE_DIR}/thirdParty/win32/libcrypto-1_1.dll" ]]; then
    SSL_SRC="${SOURCE_DIR}/thirdParty/win32"
fi

OPENSSL_COPIED=0
if [[ -n "${SSL_SRC}" ]]; then
    echo "OpenSSL из: ${SSL_SRC}"
    for dll in libssl-1_1 libcrypto-1_1; do
        cp "${SSL_SRC}/${dll}.dll" "${PORTABLE_DIR}/"
    done
    OPENSSL_COPIED=1
else
    echo "ПРЕДУПРЕЖДЕНИЕ: нет OpenSSL 1.1 (ни в SSL_DIR, ни в thirdParty/win32): https в портабле работать не будет" >&2
fi

# MSVCR100 для OpenSSL выше: QtCreator/bin собран MSVC 2010, а MinGW
# живет на msvcrt — рантайм не покрывает. Без msvcr100.dll рядом с exe
# libssl/libcrypto не грузятся и https молча не работает на машинах
# без установленного VC++ 2010 (см. fix/571). DLL подлинная, вендорится
# в thirdParty/win32 (редистрибуция разрешена лицензией пакета),
# копируется рядом с exe - Windows ищет DLL там сам
if [[ "${OPENSSL_COPIED}" == "1" ]]; then
    MSVCR100_SRC="${SOURCE_DIR}/thirdParty/win32/msvcr100.dll"
    if [[ -f "${MSVCR100_SRC}" ]]; then
        cp "${MSVCR100_SRC}" "${PORTABLE_DIR}/"
    else
        echo "ОШИБКА: есть OpenSSL, но нет ${MSVCR100_SRC}: https будет сломан" >&2
        exit 6
    fi
fi

# --------------------------------------------------------------------------
# Плагины Qt
# --------------------------------------------------------------------------

# platforms обязателен (qwindows), imageformats для картинок и svg-иконок,
# iconengines для svg-иконок. mediaservice это бэкенд голосовых заметок,
# audio это вывод звука: без них плеер и запись молча не работают.
# sqldrivers обязателен: без qsqlite молча не работает FTS-индекс
# текстов (см. 502), поиск откатывается на линейный без ошибок.
# Как в Linux: без Qt5Svg рядом все падает, он уже скопирован выше
mkdir -p "${PORTABLE_DIR}/plugins"
for plugin in platforms imageformats iconengines mediaservice audio sqldrivers; do
    if [[ -d "${QT_SDK}/plugins/${plugin}" ]]; then
        mkdir -p "${PORTABLE_DIR}/plugins/${plugin}"
        cp "${QT_SDK}/plugins/${plugin}/"*.dll "${PORTABLE_DIR}/plugins/${plugin}/" 2>/dev/null || true
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: нет плагинов ${plugin} в ${QT_SDK}/plugins" >&2
    fi
done

# qt.conf: Qt ищет плагины рядом с программой
cat > "${PORTABLE_DIR}/qt.conf" <<'EOF'
[Paths]
Prefix=.
Plugins=plugins
EOF

# AI-пак в ai\: то же зеркало, что в native-скрипте
# (embed: llama-server.exe + Kasya-Q4 + Dense; tinyasr всегда;
# sherpa/GigaAM — только по --with-gigaam; MinGit для истории всегда).
# Бинарей под Wine здесь обычно нет — пропуск с предупреждением,
# а не падение
WITH_SIDECARS="${WITH_SIDECARS:-1}"
# Модульность AI-пака (feat/306): дефолт — минимум (embed-Q4 + tinyasr);
# точный GigaAM-контур — только по --with-gigaam; векторизация выкл —
# по --no-embed. MinGit (история) и ffmpeg (tinyasr-декод) — всегда
WITH_EMBED="${WITH_EMBED:-1}"
WITH_GIGAAM="${WITH_GIGAAM:-0}"

if [[ "${WITH_SIDECARS}" -eq 1 ]]; then
    mkdir -p "${PORTABLE_DIR}/ai/asr"
    if [[ "${WITH_EMBED}" -eq 1 ]]; then
        mkdir -p "${PORTABLE_DIR}/ai/embed"
    fi
    if [[ "${WITH_GIGAAM}" -eq 1 ]]; then
        mkdir -p "${PORTABLE_DIR}/ai/asr/gigaam"
    fi

    if [[ "${WITH_EMBED}" -eq 1 ]]; then
    # Allowlist вместо *.dll (feat/307): тулы bench/cli и rpc серверу
    # не нужны (~4М мусора); из arch — x64 + haswell + zen4 + alderlake.
    # libomp.dll нужен (OpenMP-треды). Остальные 10 arch сервер
    # покрывает фолбэком
    LLAMA_SRC="${LLAMA_DIR:-${KASYA_PROBE:-}/llama/llama-b12977}"
    if [[ -f "${LLAMA_SRC}/llama-server.exe" ]]; then
        cp "${LLAMA_SRC}/llama-server.exe" "${PORTABLE_DIR}/ai/embed/"
        for dll in llama-server-impl.dll llama-common.dll llama.dll \
                   mtmd.dll ggml.dll ggml-base.dll libomp.dll; do
            if [[ -f "${LLAMA_SRC}/${dll}" ]]; then
                cp "${LLAMA_SRC}/${dll}" "${PORTABLE_DIR}/ai/embed/"
            else
                echo "ПРЕДУПРЕЖДЕНИЕ: нет ${dll} (см. --llama-dir)" >&2
            fi
        done
        for arch in x64 haswell zen4 alderlake; do
            if [[ -f "${LLAMA_SRC}/ggml-cpu-${arch}.dll" ]]; then
                cp "${LLAMA_SRC}/ggml-cpu-${arch}.dll" "${PORTABLE_DIR}/ai/embed/"
            else
                echo "ПРЕДУПРЕЖДЕНИЕ: нет arch-бэкенда ${arch} (фолбэк через x64)" >&2
            fi
        done
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: нет llama-server.exe (см. --llama-dir)" >&2
    fi

    # Вес Каси: Q4_K_M по умолчанию (паритет spike 2026-12-13),
    # имя в паке унифицировано (kasya.gguf), квантовка — в model.txt
    GGUF_SRC=""
    if [[ -n "${KASYA_GGUF:-}" ]]; then
        GGUF_SRC="${KASYA_GGUF}"
    elif [[ -f "${KASYA_PROBE:-}/kasya-q4.gguf" ]]; then
        GGUF_SRC="${KASYA_PROBE:-}/kasya-q4.gguf"
    elif [[ -f "${KASYA_PROBE:-}/kasya-q8_0.gguf" ]]; then
        echo "ПРЕДУПРЕЖДЕНИЕ: нет kasya-q4.gguf, беру Q8_0 (+52 МБ)" >&2
        GGUF_SRC="${KASYA_PROBE:-}/kasya-q8_0.gguf"
    fi
    if [[ -n "${GGUF_SRC}" && -f "${GGUF_SRC}" ]]; then
        cp "${GGUF_SRC}" "${PORTABLE_DIR}/ai/embed/kasya.gguf"
        {
            echo "model: $(basename "${GGUF_SRC}")"
            echo "sha256: $(sha256sum "${GGUF_SRC}" 2>/dev/null | cut -d' ' -f1)"
            [[ "$(basename "${GGUF_SRC}")" == "kasya-q4.gguf" ]] && echo "parity: Q4_K_M HARD 10/12 vs Q8 (spike 2026-12-13)"
        } > "${PORTABLE_DIR}/ai/embed/model.txt"
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: нет модели Kasya (см. --kasya-gguf)" >&2
    fi

    for w in dense_w.f32 dense_b.f32; do
        if [[ -n "${KASYA_PROBE:-}" && -f "${KASYA_PROBE}/$w" ]]; then
            cp "${KASYA_PROBE}/$w" "${PORTABLE_DIR}/ai/embed/"
        else
            echo "ПРЕДУПРЕЖДЕНИЕ: нет Dense-веса $w" >&2
        fi
    done
    fi # WITH_EMBED

    if [[ "${WITH_GIGAAM}" -eq 1 ]]; then
    SHERPA_SRC="${SHERPA_BIN:-}"
    if [[ -z "${SHERPA_SRC}" && -n "${GIGAAM_PROBE:-}" ]]; then
        SHERPA_SRC="$(find "${GIGAAM_PROBE}" -maxdepth 3 -iname "sherpa-onnx-offline.exe" 2>/dev/null | head -1 || true)"
    fi
    if [[ -n "${SHERPA_SRC}" && -f "${SHERPA_SRC}" ]]; then
        cp "${SHERPA_SRC}" "${PORTABLE_DIR}/ai/asr/sherpa-onnx-offline.exe"
        # shared-сборка тянет onnxruntime + sherpa DLL: лежат рядом
        # в bin/ и в ../lib/ (линковочные .lib не нужны)
        sherpa_dir="$(dirname "${SHERPA_SRC}")"
        for sdll in "${sherpa_dir}/"*.dll "${sherpa_dir}/../lib/"*.dll; do
            [[ -f "${sdll}" ]] || continue
            cp "${sdll}" "${PORTABLE_DIR}/ai/asr/"
        done
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: нет sherpa-onnx-offline.exe (см. --sherpa-bin)" >&2
    fi

    # Чанкер — из репо (POSIX sh + awk, без python3), а не из стенда
    CHUNKER_SRC="${SOURCE_DIR}/app/tools/transcribe-server/chunk_audio.sh"
    if [[ -f "${CHUNKER_SRC}" ]]; then
        cp "${CHUNKER_SRC}" "${PORTABLE_DIR}/ai/asr/"
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: нет ${CHUNKER_SRC}" >&2
    fi

    # Бинарь HTTP-транскрибации из той же сборки (mytetra.pro):
    # предсказуемый bin/, запасной вариант — поиск по сборке
    SRV_BIN="${BUILD_DIR}/app/tools/transcribe-server/bin/transcribe-server.exe"
    if [[ ! -f "${SRV_BIN}" ]]; then
        SRV_BIN="$(find "${BUILD_DIR}" -name transcribe-server.exe 2>/dev/null | head -1 || true)"
    fi
    if [[ -n "${SRV_BIN}" && -f "${SRV_BIN}" ]]; then
        cp "${SRV_BIN}" "${PORTABLE_DIR}/ai/asr/transcribe-server.exe"
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: нет transcribe-server.exe в сборке: пересоберите" >&2
    fi
    fi # WITH_GIGAAM (sherpa/chunker/server)

    # MinGit (git + POSIX shell): история заметок (GitHelper дергает
    # plain git) + запуск chunk_audio.sh без Git Bash. Дерево целиком:
    # cmd/git.exe сам находит свои DLL в соседних каталогах
    if [[ -n "${MINGIT_DIR:-}" && -d "${MINGIT_DIR}" ]]; then
        mkdir -p "${PORTABLE_DIR}/ai/asr/mingit"
        cp -r "${MINGIT_DIR}/." "${PORTABLE_DIR}/ai/asr/mingit/"
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: нет MinGit (см. --mingit-dir): без него нет истории заметок и нарезки аудио" >&2
    fi

    # Аплеты busybox — только для чанкера GigaAM (feat/306):
    # sh/awk/grep/sed/cat/head/mkdir для chunk_audio.sh
    if [[ "${WITH_GIGAAM}" -eq 1 ]]; then
    BB_EXE="${PORTABLE_DIR}/ai/asr/mingit/ucrt64/bin/busybox.exe"
    if [[ -f "${BB_EXE}" ]]; then
        mkdir -p "${PORTABLE_DIR}/ai/asr/toolbox"
        for app in sh awk grep sed cat head mkdir printf tr; do
            cp "${BB_EXE}" "${PORTABLE_DIR}/ai/asr/toolbox/${app}.exe"
        done
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: нет busybox.exe в MinGit: чанкер не запустится" >&2
    fi
    fi # WITH_GIGAAM (toolbox)

    # ffmpeg.exe для нарезки (ffprobe не нужен: длительность снимается
    # из stderr ffmpeg, см. chunk_audio.sh)
    if [[ -n "${FFMPEG_BIN:-}" && -f "${FFMPEG_BIN}" ]]; then
        cp "${FFMPEG_BIN}" "${PORTABLE_DIR}/ai/asr/ffmpeg.exe"
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: нет ffmpeg.exe (см. --ffmpeg-bin): нарезка аудио не сработает" >&2
    fi

    if [[ "${WITH_GIGAAM}" -eq 1 ]]; then
    for gf in model.int8.onnx tokens.txt; do
        if [[ -n "${GIGAAM_PROBE:-}" && -f "${GIGAAM_PROBE}/${gf}" ]]; then
            cp "${GIGAAM_PROBE}/${gf}" "${PORTABLE_DIR}/ai/asr/gigaam/"
        else
            echo "ПРЕДУПРЕЖДЕНИЕ: нет ${gf} в GIGAAM_PROBE" >&2
        fi
    done
    fi # WITH_GIGAAM (модель)

    # Быстрый контур: tinyasr-cli.exe (Rust staticlib + пара системных
    # DLL, onnxruntime не нужен) + модель en-ru-uk + Silero VAD.
    # Отдельный процесс, GPL-3.0: LICENSE и SOURCE.txt рядом.
    # Без чанкера: движок длинные файлы ест сам, раннер вызывает
    # напрямую (isAvailable в TinyTranscriptRunner)
    mkdir -p "${PORTABLE_DIR}/ai/asr/tinyasr"
    TINY_CLI="${TINYASR_BIN:-}"
    if [[ -f "${TINY_CLI}" ]]; then
        cp "${TINY_CLI}" "${PORTABLE_DIR}/ai/asr/tinyasr/tinyasr-cli.exe"
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: нет tinyasr-cli.exe (${TINY_CLI}): соберите app/tools/tinyasr-cli/build-win.sh" >&2
    fi

    for tf in en-ru-uk.tzf.gz silero_vad.onnx.gz; do
        if [[ -n "${TINYASR_PROBE:-}" && -f "${TINYASR_PROBE}/models/${tf}" ]]; then
            gzip -dc "${TINYASR_PROBE}/models/${tf}" > "${PORTABLE_DIR}/ai/asr/tinyasr/${tf%.gz}"
        else
            echo "ПРЕДУПРЕЖДЕНИЕ: нет ${tf} в ${TINYASR_PROBE}/models" >&2
        fi
    done

    if [[ -n "${TINYASR_PROBE:-}" && -f "${TINYASR_PROBE}/LICENSE" ]]; then
        cp "${TINYASR_PROBE}/LICENSE" "${PORTABLE_DIR}/ai/asr/tinyasr/LICENSE"
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: нет LICENSE tinyasr (GPL-3.0 обязан быть в паке)" >&2
    fi

    cat > "${PORTABLE_DIR}/ai/asr/tinyasr/SOURCE.txt" <<'EOF2'
tinyasr: https://github.com/dkaraush/tinyasr
commit 70ba462fabf7683f1da0252f8223a94396aca4f6 (2026-12-12)
license: GPL-3.0-or-later (code and models)
wrapper: app/tools/tinyasr-cli (tinycli.c GPL-3.0-or-later + build-win.sh,
separate process)
EOF2

    if [[ "${WITH_EMBED}" -eq 1 ]]; then
    cat > "${PORTABLE_DIR}/ai/embed/start-embed.bat" <<'BATEOF'
@echo off
set EMBED=%~dp0
set PORT=%SEMSIDE_PORT%
if "%PORT%"=="" set PORT=8090
if not exist "%EMBED%llama-server.exe" echo no llama-server.exe & exit /b 2
if not exist "%EMBED%kasya.gguf" echo no kasya.gguf & exit /b 2
echo llama-server on port %PORT%, Ctrl-C to stop
"%EMBED%llama-server.exe" -m "%EMBED%kasya.gguf" --embeddings --pooling mean -c 2048 -ub 2048 --port %PORT%
BATEOF
    fi # WITH_EMBED (start-embed.bat)

    if [[ "${WITH_GIGAAM}" -eq 1 ]]; then
    cat > "${PORTABLE_DIR}/ai/asr/start-asr.bat" <<'BATEOF'
@echo off
set ASR=%~dp0
set PORT=%TRANSCRIBE_PORT%
if "%PORT%"=="" set PORT=8091
if not exist "%ASR%transcribe-server.exe" echo no transcribe-server.exe & exit /b 2
if "%GIGAAM_CHUNKER%"=="" set GIGAAM_CHUNKER=%ASR%chunk_audio.sh
if "%GIGAAM_BIN%"=="" set GIGAAM_BIN=%ASR%sherpa-onnx-offline.exe
if "%GIGAAM_MODEL%"=="" set GIGAAM_MODEL=%ASR%gigaam\model.int8.onnx
if "%GIGAAM_TOKENS%"=="" set GIGAAM_TOKENS=%ASR%gigaam\tokens.txt
if "%TRANSCRIBE_SH%"=="" set TRANSCRIBE_SH=%ASR%toolbox\sh.exe
set "PATH=%ASR%toolbox;%ASR%;%PATH%"
"%ASR%transcribe-server.exe" --port %PORT%
BATEOF
    fi # WITH_GIGAAM (start-asr.bat)

    cat > "${PORTABLE_DIR}/mytetra-win-portable.bat" <<'BATEOF'
@echo off
set MYTETRA_DIR=%~dp0
if exist "%MYTETRA_DIR%ai" (
    if "%SEMSIDE_PROBE%"=="" set SEMSIDE_PROBE=%MYTETRA_DIR%ai\embed
    if "%SEMSIDE_URL%"=="" set SEMSIDE_URL=http://127.0.0.1:8090
    if exist "%MYTETRA_DIR%ai\asr\gigaam\model.int8.onnx" (
        if "%GIGAAM_CHUNKER%"=="" set GIGAAM_CHUNKER=%MYTETRA_DIR%ai\asr\chunk_audio.sh
        if "%GIGAAM_BIN%"=="" set GIGAAM_BIN=%MYTETRA_DIR%ai\asr\sherpa-onnx-offline.exe
        if "%GIGAAM_MODEL%"=="" set GIGAAM_MODEL=%MYTETRA_DIR%ai\asr\gigaam\model.int8.onnx
        if "%GIGAAM_TOKENS%"=="" set GIGAAM_TOKENS=%MYTETRA_DIR%ai\asr\gigaam\tokens.txt
        if "%TRANSCRIBE_SH%"=="" set TRANSCRIBE_SH=%MYTETRA_DIR%ai\asr\toolbox\sh.exe
    )
    if "%TINYASR_BIN%"=="" set TINYASR_BIN=%MYTETRA_DIR%ai\asr\tinyasr\tinyasr-cli.exe
    if "%TINYASR_MODEL%"=="" set TINYASR_MODEL=%MYTETRA_DIR%ai\asr\tinyasr\en-ru-uk.tzf
    if "%TINYASR_VAD%"=="" set TINYASR_VAD=%MYTETRA_DIR%ai\asr\tinyasr\silero_vad.onnx
    set "PATH=%MYTETRA_DIR%ai\asr;%MYTETRA_DIR%ai\asr\mingit\cmd;%MYTETRA_DIR%ai\asr\mingit\ucrt64\bin;%MYTETRA_DIR%ai\asr\mingit\mingw64\bin;%PATH%"
    if exist "%MYTETRA_DIR%ai\asr\toolbox" set "PATH=%MYTETRA_DIR%ai\asr\toolbox;%PATH%"
)
start "" "%MYTETRA_DIR%mytetra.exe" %*
BATEOF
else
    echo "AI-пак пропущен (WITH_SIDECARS=0)"
fi

cat > "${PORTABLE_DIR}/PORTABLE.txt" <<'EOF'
MyTetra portable для Windows
============================
Запуск: mytetra.exe (двойной клик, DLL рядом подхватываются сами)
Запуск с AI-паком: mytetra-win-portable.bat (прокидывает пути
  ai\ в приложение; двойной клик по exe переменных не получит)

Первый запуск открывает диалог установки: выбирается портабельный
режим (база и настройки рядом с программой) или стандартный.
Конфигов и данных в поставке нет специально, все создается само.

Глобальный хоткей клиппера вешается средствами Windows на команду:
  "путь\mytetra.exe" --control --clipboard
MyTetra при этом должна быть запущена.

AI-пак (папка ai\, по умолчанию только embed-Q4 + tinyasr;
точный GigaAM — по --with-gigaam):
  векторизация:  ai\embed\start-embed.bat (llama-server + Kasya-Q4,
              http://127.0.0.1:8090; дальше «Индекс» в поиске
              пересобирает chunks.sqlite рядом с базой);
              без ai\embed поиск работает только по словам;
  расшифровка-точная (--with-gigaam): ai\asr\start-asr.bat
              (transcribe-server + sherpa + GigaAM на
              http://127.0.0.1:8091): один движок по HTTP для любого UI;
              нарезка через MinGit/busybox (ai\asr\toolbox\sh.exe) +
              ffmpeg.exe, python не нужен.
              история заметок — через MinGit (ai\asr\mingit).
  GIGAAM_URL=http://адрес:8091 — брать расшифровку с HTTP-сервера
              вместо локального прогона (для Wine: указать адрес
              линуксового start-asr.sh).
  быстрая расшифровка (дефолт, без чанкера): ai\asr\tinyasr\tinyasr-cli.exe
              en-ru-uk.tzf silero_vad.onnx file.wav ru;
              другие языки — .tzf.gz из репо tinyasr с того же пина,
              LICENSE рядом (GPL-3.0, отдельный процесс).
Без ai\ программа работает как обычно.
Исходники бандлового софта (GPL): ffmpeg — https://www.gyan.dev/ffmpeg/builds/,
git — https://github.com/git-for-windows/git/releases (MinGit).
EOF

# --------------------------------------------------------------------------
# Итог
# --------------------------------------------------------------------------

VERSION="$(grep -E '^#define APPLICATION_RELEASE_(VERSION|SUBVERSION|MICROVERSION)' \
              "${SOURCE_DIR}/app/src/main.h" | awk '{print $3}' | paste -sd. -)"

echo "Готово. Версия ${VERSION}"
echo "Содержимое ${PORTABLE_DIR}:"
ls -lh "${PORTABLE_DIR}" | tail -n +2 | awk '{print "  " $9 "  " $5}'
echo "Размер папки: $(du -sh "${PORTABLE_DIR}" | awk '{print $1}')"
echo
echo "Запуск: ${PORTABLE_DIR}/mytetra.exe"

# --------------------------------------------------------------------------
# Дымовой тест: копия результата с зерном базы, запуск в offscreen
# под Wine. Процесс должен жить, падение от недостающих DLL было бы
# сразу. Зерно только в копии, в поставке конфигов и данных нет
# --------------------------------------------------------------------------

if [[ "${DO_SMOKE}" -eq 1 ]]; then
    echo "Дымовой тест"
    SMOKE_DIR="$(mktemp -d)"
    cp -r "${PORTABLE_DIR}/." "${SMOKE_DIR}/"
    mkdir -p "${SMOKE_DIR}/data/base/seed00000000000001"
    cp "${SOURCE_DIR}/app/bin/resource/standartdata/mytetra.xml" "${SMOKE_DIR}/data/" 2>/dev/null || true
    cp "${SOURCE_DIR}/app/bin/resource/standartdata/database.ini" "${SMOKE_DIR}/data/" 2>/dev/null || true
    cp "${SOURCE_DIR}/app/bin/resource/standartdata/base/1300000000aaaaaaaaa2/text.html" "${SMOKE_DIR}/data/base/seed00000000000001/" 2>/dev/null || true
    printf '[General]\nprintdebugmessages=true\n' > "${SMOKE_DIR}/conf.ini"
    ( cd "${SMOKE_DIR}" && QT_QPA_PLATFORM=offscreen timeout 60 wine ./mytetra.exe >smoke.log 2>&1 ) &
    SMOKE_PID=$!
    sleep 45
    if kill -0 $SMOKE_PID 2>/dev/null; then
        echo "Дымовой тест пройден: процесс жив"
        kill $SMOKE_PID 2>/dev/null || true
    else
        echo "ОШИБКА: дымовой тест провален, процесс умер, лог:" >&2
        tail -20 "${SMOKE_DIR}/smoke.log" >&2
        rm -rf "${SMOKE_DIR}"
        exit 6
    fi
    rm -rf "${SMOKE_DIR}"
fi

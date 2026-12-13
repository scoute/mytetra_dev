#!/usr/bin/env bash
# Сборка портабельной версии MyTetra для Linux.
# Все компоненты складываются в одну папку: бинарь mytetra, бинарь
# mimetex для формул, копии библиотек Qt и ее зависимостей в lib,
# плагины Qt в plugins, qt.conf и скрипт запуска start.sh.
# Настоящий portable: Qt лежит рядом с программой и не берется из
# системы. Никаких инсталляторов и пакетов.
#
# Конфигов и данных в поставке НЕТ специально: при первом запуске
# диалог установки сам создаст conf.ini, базу и корзину (портабельный
# или стандартный режим на выбор). Привезенный conf.ini от другой
# версии приводил к незапуску с ручной чисткой, больше так не делаем.
#
# Использование:
#   ./build_portable_linux.sh            без параметров: исходники откуда
#                                        запущен скрипт, сборка из каталога
#                                        Qt Creator, Qt SDK из его Makefile,
#                                        результат рядом в MyTetra-lin-portable
#   ./build_portable_linux.sh --clean    предварительно очистить сборочный каталог
#   ./build_portable_linux.sh --jobs 4   число потоков сборки
#   ./build_portable_linux.sh --portable-dir /путь/к/папке   куда сложить сборку
#   ./build_portable_linux.sh --system-libs  копировать и системные библиотеки,
#                                         вплоть до графики X11
#   ./build_portable_linux.sh --qt /путь/к/Qt   корень Qt SDK
#   ./build_portable_linux.sh --src /путь/к/исходникам
#   ./build_portable_linux.sh --build-dir /путь/к/сборке
#                                         (по умолчанию ищется каталог
#                                         сборки Qt Creator в build/)
#   ./build_portable_linux.sh --no-build  не собирать, только упаковать
#                                         готовое из сборочного каталога
#   ./build_portable_linux.sh --strip     вырезать отладочные символы
#   ./build_portable_linux.sh --smoke     тестовый запуск результата в offscreen
#   ./build_portable_linux.sh --no-sidecars  без AI-пака (только программа
#                                         + словари, модели не пакуются)
#   ./build_portable_linux.sh --no-embed  без векторизации (поиск только
#                                         по словам, -~160 МБ)
#   ./build_portable_linux.sh --with-gigaam  плюс точный GigaAM-контур
#                                         (+~270 МБ: sherpa + модель 231М)
#   ./build_portable_linux.sh --kasya-probe DIR  стенд семантики (llama-server,
#                                         Kasya-Q4, Dense)
#   ./build_portable_linux.sh --gigaam-probe DIR  стенд транскрибации (sherpa,
#                                         GigaAM, chunker)
#   ./build_portable_linux.sh --llama-dir DIR --kasya-gguf FILE --sherpa-bin FILE
#                                         точечные перекрытия источников

set -euo pipefail

# --------------------------------------------------------------------------
# Хардкод параметров сборки. Правьте под свою машину.
# --------------------------------------------------------------------------

# Qt SDK. Основной путь и запасной: на разных машинах Qt стоит в разном месте
QT_SDK="/media/user/data/Qt_installed/5.15.2/gcc_64"
QT_SDK_FALLBACK="/media/user/m2data/Qt_deb11/5.15.2/gcc_64"

# Исходники проекта с файлом mytetra.pro. По умолчанию корень репозитория,
# посчитанный от места скрипта: работает из любой копии без параметров
SCRIPT_PATH="$(readlink -e "$0" 2>/dev/null || echo "$0")"
SOURCE_DIR="$(cd "$(dirname "${SCRIPT_PATH}")" && pwd)"

# Каталог сборки. Пусто значит автоопределение: ищется каталог сборки
# Qt Creator (build/*/app/Makefile), берется самый свежий.
# Явное значение перекрывает автоопределение
BUILD_DIR=""

# Папка готовой портабельной версии. Пусто значит рядом с исходниками,
# считается после разбора аргументов (важен порядок с --src)
PORTABLE_DIR=""
PORTABLE_DIR_EXPLICIT=0

# Число потоков по умолчанию
JOBS="$(nproc)"

# Очистка сборочного каталога перед сборкой: 1 да, 0 нет
CLEAN_BUILD=0

# Копировать ли системные библиотеки (X11, GL, Kerberos). По умолчанию
# берем системные: на любой desktop-машине они есть, а папка остается
# разумного размера. Для переноса на голую систему без X11: --system-libs
COPY_SYSTEM_LIBS=0

# Собирать ли исходники (1) или только упаковать готовое (0)
DO_BUILD=1

# Вырезать ли отладочные символы из бинарей (1 да, 0 нет)
DO_STRIP=1

# Тестовый запуск результата в offscreen (1 да, 0 нет)
DO_SMOKE=0

# Сайдкары AI heavy-ветки лежат в ai/: ai/embed (llama-server +
# Kasya-Q4 + Dense для семантики), ai/asr (sherpa + GigaAM + chunker
# + быстрый tinyasr для транскрибации), словари hunspell отдельно ниже (без них спеллчекер
# молча не работает). Дефолт AI-пака ~200 МБ (embed-Q4 + tinyasr);
# GigaAM-контур (+~270 МБ) — только --with-gigaam. Отключаемо:
# --no-sidecars. Источники по умолчанию — стенды разработчика,
# на чужой машине задаются опциями (иначе предупреждение
# и сборка без сайдкаров, а не падение)
WITH_SIDECARS=1
# Модульность AI-пака (feat/306, "больше не значит лучше"):
# дефолт — минимум (embed-Q4 + tinyasr, ~200М); точный GigaAM-контур
# (+270М) — только по --with-gigaam; векторизация выкл — --no-embed
WITH_EMBED=1
WITH_GIGAAM=0
KASYA_PROBE="/media/user/m2data/mytetra-tmp-workspace/kasya-probe"
GIGAAM_PROBE="/media/user/m2data/mytetra-tmp-workspace/gigaam-probe"
TINYASR_PROBE="/media/user/m2data/mytetra-tmp-workspace/tinyasr-probe"
LLAMA_DIR=""
KASYA_GGUF=""
SHERPA_BIN=""
TINYASR_BIN=""

# --------------------------------------------------------------------------
# Разбор аргументов
# --------------------------------------------------------------------------

while [[ $# -gt 0 ]]; do
    case "$1" in
        --clean)
            CLEAN_BUILD=1
            shift
            ;;
        --jobs)
            JOBS="$2"
            shift 2
            ;;
        --portable-dir)
            PORTABLE_DIR="$2"
            PORTABLE_DIR_EXPLICIT=1
            shift 2
            ;;
        --system-libs)
            COPY_SYSTEM_LIBS=1
            shift
            ;;
        --qt)
            QT_SDK="$2"
            QT_SDK_FALLBACK=""
            shift 2
            ;;
        --src)
            SOURCE_DIR="$2"
            shift 2
            ;;
        --build-dir)
            BUILD_DIR="$2"
            shift 2
            ;;
        --no-build)
            DO_BUILD=0
            shift
            ;;
        --strip)
            DO_STRIP=1
            shift
            ;;
        --no-strip)
            DO_STRIP=0
            shift
            ;;
        --smoke)
            DO_SMOKE=1
            shift
            ;;
        --no-sidecars)
            WITH_SIDECARS=0
            shift
            ;;
        --with-sidecars)
            WITH_SIDECARS=1
            shift
            ;;
        --no-embed)
            WITH_EMBED=0
            shift
            ;;
        --with-gigaam)
            WITH_GIGAAM=1
            shift
            ;;
        --kasya-probe)
            KASYA_PROBE="$2"
            shift 2
            ;;
        --gigaam-probe)
            GIGAAM_PROBE="$2"
            shift 2
            ;;
        --llama-dir)
            LLAMA_DIR="$2"
            shift 2
            ;;
        --kasya-gguf)
            KASYA_GGUF="$2"
            shift 2
            ;;
        --sherpa-bin)
            SHERPA_BIN="$2"
            shift 2
            ;;
        --tinyasr-probe)
            TINYASR_PROBE="$2"
            shift 2
            ;;
        --tinyasr-bin)
            TINYASR_BIN="$2"
            shift 2
            ;;
        --help)
            sed -n '2,30p' "$0"
            exit 0
            ;;
        *)
            echo "Неизвестный аргумент: $1" >&2
            exit 4
            ;;
    esac
done

# --------------------------------------------------------------------------
# Проверки окружения
# --------------------------------------------------------------------------

if [[ ! -f "${SOURCE_DIR}/mytetra.pro" ]]; then
    echo "ОШИБКА: в SOURCE_DIR нет mytetra.pro: ${SOURCE_DIR}" >&2
    exit 2
fi

# Папка результата по умолчанию рядом с исходниками
if [[ "${PORTABLE_DIR_EXPLICIT}" -eq 0 ]]; then
    PORTABLE_DIR="$(dirname "${SOURCE_DIR}")/MyTetra-lin-portable"
fi

# Каталог сборки: если не задан явно, ищется каталог сборки Qt Creator
# (build/*/app/Makefile), берется самый свежий. Тогда же собирается
# в нем, исходники не засоряются
if [[ -z "${BUILD_DIR}" ]]; then
    BUILD_DIR="$(find "${SOURCE_DIR}/build" -maxdepth 3 -name Makefile -path "*/app/*" -printf "%T@ %h\n" 2>/dev/null | sort -rn | head -1 | awk '{print $2}' | xargs -r dirname 2>/dev/null || true)"
    if [[ -n "${BUILD_DIR}" ]]; then
        echo "Каталог сборки Qt Creator: ${BUILD_DIR}"
    else
        echo "ОШИБКА: каталог сборки не найден в ${SOURCE_DIR}/build" >&2
        echo "Соберите проект в Qt Creator или задайте --build-dir." >&2
        exit 2
    fi
fi

# Qt SDK: сначала явные варианты, затем qmake из каталога сборки
# (Qt Creator прописывает его в app/Makefile), затем qmake из PATH
if [[ ! -x "${QT_SDK}/bin/qmake" ]]; then
    if [[ -n "${QT_SDK_FALLBACK}" && -x "${QT_SDK_FALLBACK}/bin/qmake" ]]; then
        QT_SDK="${QT_SDK_FALLBACK}"
    fi
fi

if [[ ! -x "${QT_SDK}/bin/qmake" ]]; then
    MAKEFILE_QMAKE="$(grep -m1 "^QMAKE" "${BUILD_DIR}/app/Makefile" 2>/dev/null | awk -F'= *' '{print $2}' || true)"
    if [[ -n "${MAKEFILE_QMAKE}" && -x "${MAKEFILE_QMAKE}" ]]; then
        QT_SDK="$(dirname "$(dirname "${MAKEFILE_QMAKE}")")"
        echo "Qt SDK из каталога сборки: ${QT_SDK}"
    fi
fi

if [[ ! -x "${QT_SDK}/bin/qmake" ]] && command -v qmake >/dev/null 2>&1; then
    QT_SDK="$(qmake -query QT_INSTALL_PREFIX)"
fi

if [[ ! -x "${QT_SDK}/bin/qmake" ]]; then
    echo "ОШИБКА: не найден qmake" >&2
    echo "Проверьте QT_SDK в начале скрипта или опцию --qt." >&2
    exit 2
fi

QMAKE="${QT_SDK}/bin/qmake"
MAKE_BIN="$(command -v make || true)"

# Каталоги библиотек и плагинов спрашиваем у самого qmake, а не выводим
# из префикса: в SDK-раскладке (наш Qt 5.15.2) это ${QT_SDK}/lib и
# ${QT_SDK}/plugins, а в системном Qt Debian это multiarch-пути
# (/usr/lib/x86_64-linux-gnu и .../qt5/plugins). Без этого на Debian
# плагины не находились, папка plugins оставалась пустой и портабл
# падал на старте (см. 603)
QT_LIB_DIR="$("${QMAKE}" -query QT_INSTALL_LIBS 2>/dev/null || true)"
[ -d "${QT_LIB_DIR}" ] || QT_LIB_DIR="${QT_SDK}/lib"
QT_PLUGINS_DIR="$("${QMAKE}" -query QT_INSTALL_PLUGINS 2>/dev/null || true)"
[ -d "${QT_PLUGINS_DIR}" ] || QT_PLUGINS_DIR="${QT_SDK}/plugins"

if [[ -z "${MAKE_BIN}" ]]; then
    echo "ОШИБКА: не найден make" >&2
    exit 2
fi

echo "Qt SDK:      ${QT_SDK}"
echo "Qt libs:     ${QT_LIB_DIR}"
echo "Qt plugins:  ${QT_PLUGINS_DIR}"
echo "Исходники:   ${SOURCE_DIR}"
echo "Сборка:      ${BUILD_DIR}"
echo "Результат:   ${PORTABLE_DIR}"
echo "Потоки:      ${JOBS}"
echo

# --------------------------------------------------------------------------
# Сборка
# --------------------------------------------------------------------------

if [[ "${DO_BUILD}" -eq 1 ]]; then
    if [[ "${CLEAN_BUILD}" -eq 1 && -d "${BUILD_DIR}" ]]; then
        echo "Очищаю сборочный каталог"
        rm -rf "${BUILD_DIR}"
    fi

    mkdir -p "${BUILD_DIR}"
    cd "${BUILD_DIR}"

    # mimetex пишет объекты и бинарь в дерево исходников
    # (thirdParty/mimetex/build) даже при сборке вне исходников.
    # Там могут лежать артефакты другой платформы (PE после Wine):
    # чужой линкер их не ест. Каталог в .gitignore, чистим
    rm -rf "${SOURCE_DIR}/thirdParty/mimetex/build"
    mkdir -p "${SOURCE_DIR}/thirdParty/mimetex/build/obj" \
             "${SOURCE_DIR}/thirdParty/mimetex/build/bin"

    # qmake создает Makefile, make собирает. mimetex собирается как отдельный
    # проект и копируется рядом с mytetra, поэтому собирается весь mytetra.pro
    # Портабл — всегда релиз: BUILD_TYPE=release перекрывает дефолт
    # app.pro, CONFIG+=release CONFIG-=debug — штатный релиз thirdParty/*.
    # Без этого qmake молча дает дебаг (-g без -O, ~200 МБ вместо ~7 МБ)
    "${QMAKE}" "${SOURCE_DIR}/mytetra.pro" BUILD_TYPE=release CONFIG+=release CONFIG-=debug
    "${MAKE_BIN}" -j"${JOBS}"
fi

# --------------------------------------------------------------------------
# Проверка результата сборки
# --------------------------------------------------------------------------

BUILT_DIR="${BUILD_DIR}/app/bin"

if [[ ! -x "${BUILT_DIR}/mytetra" ]]; then
    echo "ОШИБКА: не собран mytetra в ${BUILT_DIR}" >&2
    exit 3
fi

# mimetex обязателен: без него молча не рисуются формулы в заметках
if [[ ! -x "${BUILT_DIR}/mimetex" ]]; then
    echo "ОШИБКА: не собран mimetex в ${BUILT_DIR}" >&2
    echo "Без него формулы в заметках не отрисуются." >&2
    exit 3
fi

# --------------------------------------------------------------------------
# Сборка результата в портабельную папку
# --------------------------------------------------------------------------

mkdir -p "${PORTABLE_DIR}"

# Старые бинари убираются, чтобы в папке не осталось прошлой сборки.
# Конфиги и данные пользователя НЕ трогаются: их в поставке нет,
# а чужие удалять нельзя
rm -f "${PORTABLE_DIR}/mytetra" "${PORTABLE_DIR}/mimetex"

cp "${BUILT_DIR}/mytetra" "${PORTABLE_DIR}/mytetra"
cp "${BUILT_DIR}/mimetex" "${PORTABLE_DIR}/mimetex"

chmod +x "${PORTABLE_DIR}/mytetra" "${PORTABLE_DIR}/mimetex"

if [[ "${DO_STRIP}" -eq 1 ]] && command -v strip >/dev/null 2>&1; then
    strip "${PORTABLE_DIR}/mytetra" "${PORTABLE_DIR}/mimetex"
fi

# --------------------------------------------------------------------------
# Словари hunspell: SpellChecker ищет dicts/ рядом с бинарем. app.pro
# кладет их в app/bin/dicts сборочного каталога (там же mimetex),
# запасной источник — вендор thirdParty/hunspell/dicts. Без них проверка
# орфографии молча выключена (fail-open): портабл бы собирался,
# но не проверял
# --------------------------------------------------------------------------

DICTS_SRC=""
if [[ -d "${BUILT_DIR}/dicts" ]]; then
    DICTS_SRC="${BUILT_DIR}/dicts"
elif [[ -d "${SOURCE_DIR}/thirdParty/hunspell/dicts" ]]; then
    DICTS_SRC="${SOURCE_DIR}/thirdParty/hunspell/dicts"
fi

if [[ -n "${DICTS_SRC}" ]]; then
    mkdir -p "${PORTABLE_DIR}/dicts"
    cp "${DICTS_SRC}/"*.aff "${DICTS_SRC}/"*.dic "${PORTABLE_DIR}/dicts/" 2>/dev/null || true
    echo "Словари: $(ls "${PORTABLE_DIR}/dicts/"*.dic 2>/dev/null | wc -l) шт из ${DICTS_SRC}"
else
    echo "ПРЕДУПРЕЖДЕНИЕ: нет словарей (ни ${BUILT_DIR}/dicts, ни вендор): спеллчекер будет молчать" >&2
fi

# --------------------------------------------------------------------------
# Копирование библиотек Qt и ее зависимостей внутрь папки
# --------------------------------------------------------------------------

# Базовые библиотеки системы, которые берутся из системы всегда: они
# часть дистрибутива и подменять их нельзя, иначе программа не стартует
SYSTEM_LIBS_PATTERN='^(libc|libm|libdl|libpthread|librt|libresolv|libnsl|libutil|ld-linux)'

# Системные библиотеки, которые можно утащить внутрь папки по желанию:
# графика, шрифты и сетевые библиотечки Kerberos
OPTIONAL_LIBS_PATTERN='^(libX|libxcb|libGL|libglib|libgthread|libgmodule|libgobject|libgio|libEGL|libgdk|libpango|libcairo|libfontconfig|libfreetype|libkrb5|libk5crypto|libkrb5support|libcom_err|libgssapi|libkeyutils|libbsd|libmd)'

LIB_DIR="${PORTABLE_DIR}/lib"
PLUGINS_DIR="${PORTABLE_DIR}/plugins"

rm -rf "${LIB_DIR}" "${PLUGINS_DIR}"
mkdir -p "${LIB_DIR}" "${PLUGINS_DIR}"

# Пути всех библиотек, от которых зависит собранный mytetra.
# mimetex зависит только от libc, поэтому его библиотеки отдельно не нужны
mapfile -t NEEDED_LIBS < <(LD_LIBRARY_PATH="${QT_LIB_DIR}" ldd "${PORTABLE_DIR}/mytetra" | awk '{print $3}' | grep "^/")

COPIED_LIBS=0
for lib in "${NEEDED_LIBS[@]}"; do
    [[ -f "${lib}" ]] || continue

    name="$(basename "${lib}")"

    # Базовые системные библиотеки остаются в системе
    if [[ "${name}" =~ ${SYSTEM_LIBS_PATTERN} ]]; then
        continue
    fi

    # Графика и прочее системное копируется только по запросу
    if [[ "${COPY_SYSTEM_LIBS}" -eq 0 && "${name}" =~ ${OPTIONAL_LIBS_PATTERN} ]]; then
        continue
    fi

    # Копируется сам файл библиотеки и ссылка с именем, по которому ее
    # ищет загрузчик. Ссылки из каталога Qt переносить нельзя: они
    # указывают на версионные имена, которых в папке не будет
    real_lib="$(readlink -f "${lib}")"

    if [[ ! -f "${real_lib}" ]]; then
        echo "ПРЕДУПРЕЖДЕНИЕ: не найден файл библиотеки ${lib}" >&2
        continue
    fi

    cp -a "${real_lib}" "${LIB_DIR}/"

    if [[ "${name}" != "$(basename "${real_lib}")" ]]; then
        ln -sf "$(basename "${real_lib}")" "${LIB_DIR}/${name}"
    fi

    COPIED_LIBS=$((COPIED_LIBS + 1))
done

# Все библиотеки Qt копируются целиком, а не только те, что видны в ldd
# mytetra. Некоторые нужны только плагинам: например, svg-плагины
# иконок и форматов требуют Qt5Svg, а сама программа ее не линкует.
# Без нее Qt падает при загрузке плагинов, и это выглядит как
# аварийный старт без всякого сообщения
# Qt-модули, которые нужны программе и ее плагинам. Перечислены явно,
# а не все libQt5* из SDK: лишние модули весят сотни мегабайт.
# Multimedia здесь с голосовых заметок (QMediaPlayer/QMediaRecorder
# в AudioFormatter и VoiceRecorderDialog): список обязан повторять
# QT в app/app.pro, иначе портабл падает на старте без сообщений
# Плюс приватные либы платформенных плагинов (не модули app.pro,
# но без них проверка на смешивание падает, а на чужой машине
# плагин не грузится): XcbQpa для xcb, EglFSDeviceIntegration для eglfs
QT_MODULES="Core Gui Widgets Network Xml PrintSupport Svg DBus Multimedia Sql Concurrent XcbQpa EglFSDeviceIntegration"

for module in ${QT_MODULES}; do
    for qt_lib in "${QT_LIB_DIR}"/libQt5"${module}".so.5.*; do
        # Отладочные символы весят в разы больше самой библиотеки
        [[ "${qt_lib}" == *.debug ]] && continue

        [[ -f "${qt_lib}" ]] || continue

        qt_name="$(basename "${qt_lib}")"
        cp -a "${qt_lib}" "${LIB_DIR}/"

        # Ссылка с именем, по которому библиотеку ищет загрузчик
        if [[ ! -e "${LIB_DIR}/libQt5${module}.so.5" ]]; then
            ln -sf "${qt_name}" "${LIB_DIR}/libQt5${module}.so.5"
        fi

        COPIED_LIBS=$((COPIED_LIBS + 1))
    done
done

# --------------------------------------------------------------------------
# Плагины Qt: платформа отображения, форматы картинок, иконки.
# Копируются ДО транзитивного добора: добор считает их зависимости
# --------------------------------------------------------------------------

# platforms обязателен: без него Qt не выберет графическую подсистему,
# imageformats нужен для svg-иконок, iconengines для svg-иконок на файловой
# системе. mediaservice это бэкенд голосовых заметок (gstreamer-плеер
# и запись), audio это вывод звука (alsa/pulse): без них QMediaPlayer
# и QMediaRecorder молча не работают. GStreamer и ALSA при этом остаются
# системными (как X11 и GL): тащить весь звуковой стек внутрь нельзя.
# platforminputcontexts не копируется: его плагин ввода через
# ibus падает при старте в окружении без DBus, а базовый ввод с клавиатуры
# обеспечивается самой платформой.
# sqldrivers обязателен: без qsqlite молча не работает FTS-индекс
# текстов (см. 502), поиск откатывается на линейный без ошибок
for plugin in platforms imageformats iconengines mediaservice audio sqldrivers; do
    if [[ -d "${QT_PLUGINS_DIR}/${plugin}" ]]; then
        mkdir -p "${PLUGINS_DIR}/${plugin}"
        # Отладочные символы *.debug не нужны и весят половину объема
        find "${QT_PLUGINS_DIR}/${plugin}" -maxdepth 1 -type f -name '*.so' \
             -exec cp -a {} "${PLUGINS_DIR}/${plugin}/" \;
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: не найдены плагины ${plugin} в ${QT_PLUGINS_DIR}" >&2
    fi
done

# Транзитивный добор: зависимости скопированных либ и плагинов
# (ICU, XcbQpa и прочие, которых нет в явном списке). Без этого
# набор хрупкий: добавь Qt новую зависимость и портабл умрет
for target in "${LIB_DIR}"/libQt5*.so* "${PLUGINS_DIR}"/*/*.so; do
    [[ -f "${target}" ]] || continue
    while read -r dep; do
        [[ -f "${dep}" ]] || continue
        # ldd на Debian выдает /lib/..., а QT_LIB_DIR это /usr/lib/...
        # (/lib симлинк на /usr/lib): сравниваем канонические пути,
        # иначе совпадение по строке не срабатывает и добор молчит
        dep_real="$(readlink -f "${dep}")"
        qt_lib_real="$(readlink -f "${QT_LIB_DIR}")"
        qt_sdk_lib_real="$(readlink -f "${QT_SDK}/lib")"
        case "${dep_real}" in
            # SDK-раскладка: все Qt-либы в ${QT_SDK}/lib.
            # Системный Qt Debian: либы в QT_LIB_DIR (multiarch,
            # например /usr/lib/x86_64-linux-gnu), а ${QT_SDK}/lib
            # это просто /usr/lib. Без второй ветки добор на Debian
            # молча ничего не копирует и проверка на смешивание падает
            "${qt_sdk_lib_real}"/*|"${qt_lib_real}"/*)
                dep_name="$(basename "${dep}")"
                if [[ ! -e "${LIB_DIR}/${dep_name}" ]]; then
                    cp -L "${dep}" "${LIB_DIR}/"
                    COPIED_LIBS=$((COPIED_LIBS + 1))
                fi
                ;;
        esac
    done < <(LD_LIBRARY_PATH="${QT_SDK}/lib" ldd "${target}" 2>/dev/null | awk '{print $3}' | grep "^/")
done

# OpenSSL 1.1 для Qt 5.15: Qt грузит его через dlopen, в ldd его нет.
# Копируется если нашелся рядом с Qt или в системе, иначе предупреждение:
# https-качалки на такой машине не заработают
for sslname in libssl.so.1.1 libcrypto.so.1.1; do
    if [[ ! -f "${LIB_DIR}/${sslname}" ]]; then
        for cand in "${QT_SDK}/lib/${sslname}" "/usr/lib/x86_64-linux-gnu/${sslname}" "/lib/x86_64-linux-gnu/${sslname}" "/usr/lib/${sslname}"; do
            if [[ -f "${cand}" ]]; then
                cp -L "${cand}" "${LIB_DIR}/"
                break
            fi
        done
    fi
done
if [[ ! -f "${LIB_DIR}/libssl.so.1.1" ]]; then
    echo "ПРЕДУПРЕЖДЕНИЕ: libssl.so.1.1 не найден: https в портабле работать не будет" >&2
fi

# Проверка на смешивание версий Qt: ни одна забираемая либа не должна
# резолвиться в системный Qt. Иначе будет как с qsvg: падение на старте
# без сообщений, чинится только разбором ldd
MIXED=0
for target in "${PORTABLE_DIR}/mytetra" "${PLUGINS_DIR}"/*/*.so; do
    [[ -f "${target}" ]] || continue
    BAD="$(LD_LIBRARY_PATH="${LIB_DIR}" ldd "${target}" 2>/dev/null | grep "libQt5" | grep -v "${LIB_DIR}" || true)"
    if [[ -n "${BAD}" ]]; then
        echo "ОШИБКА: смешивание Qt в ${target}:" >&2
        echo "${BAD}" >&2
        MIXED=1
    fi
done
if [[ "${MIXED}" -ne 0 ]]; then
    echo "ОШИБКА: портабл тянет системный Qt, чинить зависимости" >&2
    exit 5
fi

# Проверка на неразрешенные зависимости: забытый Qt-модуль (как было
# с Multimedia) виден здесь, а не падением на чужой машине. Плагины
# тоже проверяются: у них свои зависимости от Qt
NOTFOUND=0
for target in "${PORTABLE_DIR}/mytetra" "${LIB_DIR}"/libQt5*.so* "${PLUGINS_DIR}"/*/*.so; do
    [[ -f "${target}" ]] || continue
    MISSING="$(LD_LIBRARY_PATH="${LIB_DIR}" ldd "${target}" 2>/dev/null | grep "not found" || true)"
    if [[ -n "${MISSING}" ]]; then
        echo "ОШИБКА: неразрешенные зависимости в ${target}:" >&2
        echo "${MISSING}" >&2
        NOTFOUND=1
    fi
done
if [[ "${NOTFOUND}" -ne 0 ]]; then
    echo "ОШИБКА: в портабле не хватает библиотек, чинить зависимости" >&2
    exit 5
fi

# --------------------------------------------------------------------------
# AI-пак в ai/: ai/embed (семантика: llama-server + Kasya-Q4 + Dense),
# ai/asr (транскрибация: sherpa-onnx-offline + GigaAM + chunk_audio.sh,
# быстрый контур tinyasr-cli + en-ru-uk).
# Кодских дефолтов /media/... не меняем: пути прокидываются окружением
# в start.sh ниже (явное окружение всегда побеждает). Прямой запуск
# бинаря без start.sh и так не работает (Qt берется из lib/).
# Частичная сборка честна: чего нет — то пропущено с предупреждением,
# итог печатается в конце. ffmpeg для chunker в поставку не входит
# (системный, ~70 МБ статикой тащить не стали): проверяется наличием
# --------------------------------------------------------------------------

AI_DIR="${PORTABLE_DIR}/ai"
AI_EMBED="${AI_DIR}/embed"
AI_ASR="${AI_DIR}/asr"

pack_sidecars() {
    local missing=0
    mkdir -p "${AI_ASR}"
    if [[ "${WITH_EMBED}" -eq 1 ]]; then
        mkdir -p "${AI_EMBED}"
    fi
    if [[ "${WITH_GIGAAM}" -eq 1 ]]; then
        mkdir -p "${AI_ASR}/gigaam"
    fi

    if [[ "${WITH_EMBED}" -eq 1 ]]; then
    # llama-server + его .so (RUNPATH $ORIGIN: связка переносимая,
    # копируется как есть, симлинки сохраняются через -a).
    # Allowlist вместо lib*.so* (feat/307): тулы bench/cli/completion/
    # perplexity/quantize/rpc серверу не нужны (~1.6М мусора); из arch —
    # только x64 (универсальный фолбэк) + haswell (AVX2, 2013+) +
    # zen4 + alderlake (современные AMD/Intel). Остальные 10 arch
    # (~15М) сервер покрывает фолбэком: корректность везде, только
    # пик скорости на редких AVX-512. ldd-контроль: server тянет
    # server-impl/common/llama/mtmd/ggml/ggml-base + arch-бэкенд
    local llama_src="${LLAMA_DIR:-${KASYA_PROBE}/llama/llama-b12977}"
    if [[ -x "${llama_src}/llama-server" ]]; then
        cp -a "${llama_src}/llama-server" "${AI_EMBED}/"
        for lib in libllama-server-impl.so libllama-common.so libllama.so \
                   libmtmd.so libggml.so libggml-base.so; do
            local hit=0
            for f in "${llama_src}/${lib}"*; do
                [[ -e "${f}" ]] || continue
                cp -a "${f}" "${AI_EMBED}/"
                hit=1
            done
            if [[ "${hit}" -eq 0 ]]; then
                echo "ПРЕДУПРЕЖДЕНИЕ: нет ${llama_src}/${lib}" >&2
                missing=1
            fi
        done
        for arch in x64 haswell zen4 alderlake; do
            if [[ -f "${llama_src}/libggml-cpu-${arch}.so" ]]; then
                cp -a "${llama_src}/libggml-cpu-${arch}.so" "${AI_EMBED}/"
            else
                echo "ПРЕДУПРЕЖДЕНИЕ: нет arch-бэкенда ${arch} (фолбэк через x64)" >&2
            fi
        done
        chmod +x "${AI_EMBED}/llama-server"
        echo "llama-server из: ${llama_src} (allowlist, без bench/cli/rpc)"
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: нет llama-server в ${llama_src}: семантики не будет" >&2
        missing=1
    fi

    # Вес Каси: Q4_K_M по умолчанию (102 МБ, паритет с Q8 доказан
    # spike 2026-12-13: HARD 10/12; --kasya-gguf перекрывает).
    # Имя в паке унифицировано (kasya.gguf): какая квантовка внутри —
    # в model.txt рядом. f16 не тащим: в 3 раза тяжелее без выигрыша
    local gguf_src=""
    local gguf_note=""
    if [[ -n "${KASYA_GGUF}" ]]; then
        gguf_src="${KASYA_GGUF}"
    elif [[ -f "${KASYA_PROBE}/kasya-q4.gguf" ]]; then
        gguf_src="${KASYA_PROBE}/kasya-q4.gguf"
        gguf_note="parity: Q4_K_M HARD 10/12 vs Q8 (spike 2026-12-13)"
    elif [[ -f "${KASYA_PROBE}/kasya-q8_0.gguf" ]]; then
        echo "ПРЕДУПРЕЖДЕНИЕ: нет kasya-q4.gguf, беру Q8_0 (+52 МБ)" >&2
        gguf_src="${KASYA_PROBE}/kasya-q8_0.gguf"
    fi
    if [[ -n "${gguf_src}" && -f "${gguf_src}" ]]; then
        cp "${gguf_src}" "${AI_EMBED}/kasya.gguf"
        {
            echo "model: $(basename "${gguf_src}")"
            echo "sha256: $(sha256sum "${gguf_src}" 2>/dev/null | cut -d' ' -f1)"
            [[ -n "${gguf_note}" ]] && echo "${gguf_note}"
        } > "${AI_EMBED}/model.txt"
        echo "Kasya из: ${gguf_src}"
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: нет модели Kasya (см. --kasya-gguf): семантики не будет" >&2
        missing=1
    fi

    # Dense-веса: рантайм их сам докопирует рядом с индексом
    # (SEMSIDE_PROBE — источник), сюда кладем источник
    for w in dense_w.f32 dense_b.f32; do
        if [[ -f "${KASYA_PROBE}/${w}" ]]; then
            cp "${KASYA_PROBE}/${w}" "${AI_EMBED}/"
        else
            echo "ПРЕДУПРЕЖДЕНИЕ: нет ${KASYA_PROBE}/${w}" >&2
            missing=1
        fi
    done
    fi # WITH_EMBED

    if [[ "${WITH_GIGAAM}" -eq 1 ]]; then
    # sherpa: нужен только offline-бинарь (~40 МБ), остальной зоопарк
    # static-сборки (1.4 ГБ) не тащим
    local sherpa_src="${SHERPA_BIN}"
    if [[ -z "${sherpa_src}" ]]; then
        sherpa_src="$(find "${GIGAAM_PROBE}" -maxdepth 3 -name sherpa-onnx-offline -type f 2>/dev/null | head -1 || true)"
    fi
    if [[ -n "${sherpa_src}" && -f "${sherpa_src}" ]]; then
        cp "${sherpa_src}" "${AI_ASR}/sherpa-onnx-offline"
        chmod +x "${AI_ASR}/sherpa-onnx-offline"
        echo "sherpa из: ${sherpa_src}"
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: не найден sherpa-onnx-offline в ${GIGAAM_PROBE} (см. --sherpa-bin): транскрибации не будет" >&2
        missing=1
    fi

    # Чанкер — из репо (POSIX sh + awk, без python3), а не из стенда:
    # версионируется вместе с раннером/сервером (feat/296)
    CHUNKER_SRC="${SOURCE_DIR}/app/tools/transcribe-server/chunk_audio.sh"
    if [[ -f "${CHUNKER_SRC}" ]]; then
        cp "${CHUNKER_SRC}" "${AI_ASR}/"
        chmod +x "${AI_ASR}/chunk_audio.sh"
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: нет ${CHUNKER_SRC}" >&2
        missing=1
    fi

    for gf in model.int8.onnx tokens.txt; do
        if [[ -f "${GIGAAM_PROBE}/${gf}" ]]; then
            cp "${GIGAAM_PROBE}/${gf}" "${AI_ASR}/gigaam/"
        else
            echo "ПРЕДУПРЕЖДЕНИЕ: нет ${GIGAAM_PROBE}/${gf}" >&2
            missing=1
        fi
    done

    # Бинарь HTTP-транскрибации: собирается из app/tools/transcribe-server
    # тем же make (mytetra.pro), лежит предсказуемо в bin/ сборки
    SRV_BIN="${BUILD_DIR}/app/tools/transcribe-server/bin/transcribe-server"
    if [[ -x "${SRV_BIN}" ]]; then
        cp "${SRV_BIN}" "${AI_ASR}/transcribe-server"
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: нет transcribe-server в сборке (${SRV_BIN}): пересоберите" >&2
        missing=1
    fi
    fi # WITH_GIGAAM

    # ffmpeg нужен обоим контурам (чанкера GigaAM и ресемпл tinyasr):
    # в поставку не входит (системный), только проверка
    if ! command -v ffmpeg >/dev/null 2>&1; then
        echo "ПРЕДУПРЕЖДЕНИЕ: нет ffmpeg в PATH: нарезка аудио и tinyasr не сработают" >&2
    fi

    # Быстрый контур: tinyasr-cli (Rust staticlib, один файл ~6М) +

    # Быстрый контур: tinyasr-cli (Rust staticlib, один файл ~6М) +
    # модель en-ru-uk (37М) + Silero VAD. Отдельный процесс, GPL-3.0:
    # LICENSE и SOURCE.txt рядом. Без чанкера: длинные файлы ест сам.
    mkdir -p "${AI_ASR}/tinyasr"
    TINY_CLI="${TINYASR_BIN:-${TINYASR_PROBE}/bin/tinyasr-cli}"
    if [[ -x "${TINY_CLI}" ]]; then
        cp "${TINY_CLI}" "${AI_ASR}/tinyasr/tinyasr-cli"
        echo "tinyasr-cli из: ${TINY_CLI}"
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: нет tinyasr-cli (${TINY_CLI}): соберите app/tools/tinyasr-cli/build.sh" >&2
        missing=1
    fi

    TINY_SRC="${TINYASR_PROBE}/models"
    for tf in en-ru-uk.tzf.gz silero_vad.onnx.gz; do
        if [[ -f "${TINY_SRC}/${tf}" ]]; then
            gzip -dc "${TINY_SRC}/${tf}" > "${AI_ASR}/tinyasr/${tf%.gz}"
        else
            echo "ПРЕДУПРЕЖДЕНИЕ: нет ${TINY_SRC}/${tf}" >&2
            missing=1
        fi
    done

    if [[ -f "${TINYASR_PROBE}/LICENSE" ]]; then
        cp "${TINYASR_PROBE}/LICENSE" "${AI_ASR}/tinyasr/LICENSE"
    else
        echo "ПРЕДУПРЕЖДЕНИЕ: нет LICENSE tinyasr (GPL-3.0 обязан быть в паке)" >&2
        missing=1
    fi

    cat > "${AI_ASR}/tinyasr/SOURCE.txt" <<EOF2
tinyasr: https://github.com/dkaraush/tinyasr
commit 70ba462fabf7683f1da0252f8223a94396aca4f6 (2026-12-12)
license: GPL-3.0-or-later (code and models)
wrapper: app/tools/tinyasr-cli (GPL-3.0-or-later, separate process)
EOF2

    # Подъемник семантики с теми же флагами, что стенд: эмбеддинги,
    # mean-пулинг, контекст/батч 2048 под чанки нарезки
    if [[ "${WITH_EMBED}" -eq 1 ]]; then
    cat > "${AI_EMBED}/start-embed.sh" <<'SIDEEOF'
#!/usr/bin/env bash
# Подъем сервера векторизации (llama-server + Kasya) для портабла.
# GigaAM-демон не нужен: sherpa дергается приложением по файлам.
# Запуск: ./start-embed.sh (фон: ./start-embed.sh &)
set -euo pipefail
EMBED_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MODEL="${EMBED_DIR}/kasya.gguf"
BIN="${LLAMA_BIN:-${EMBED_DIR}/llama-server}"
PORT="${SEMSIDE_PORT:-8090}"

[[ -x "${BIN}" ]] || { echo "ОШИБКА: нет ${BIN}" >&2; exit 2; }
[[ -f "${MODEL}" ]] || { echo "ОШИБКА: нет ${MODEL}" >&2; exit 2; }

if (exec 3<>"/dev/tcp/127.0.0.1/${PORT}") 2>/dev/null; then
    exec 3<&-; exec 3>&-
    echo "Порт ${PORT} уже занят: сервер, похоже, уже поднят"
    exit 1
fi

export LD_LIBRARY_PATH="${EMBED_DIR}:${LD_LIBRARY_PATH:-}"
echo "llama-server на порту ${PORT}, модель $(basename "${MODEL}"), Ctrl-C для остановки"
exec "${BIN}" -m "${MODEL}" --embeddings --pooling mean -c 2048 -ub 2048 --port "${PORT}"
SIDEEOF
    chmod +x "${AI_EMBED}/start-embed.sh"
    fi # WITH_EMBED

    # Подъемник HTTP-транскрибации: один движок (transcribe-server +
    # sherpa/GigaAM + чанкер) по HTTP для любого UI, в т.ч. Windows/Wine.
    # Пути — из каталога скрипта, перекрываются env как везде
    if [[ "${WITH_GIGAAM}" -eq 1 ]]; then
    cat > "${AI_ASR}/start-asr.sh" <<'SIDEEOF'
#!/usr/bin/env bash
# Подъем HTTP-транскрибации (transcribe-server + GigaAM) для портабла.
# Проверка: curl -X POST --data-binary @f.wav \
#   "http://127.0.0.1:8091/transcribe?name=f.wav"
# Запуск: ./start-asr.sh (фон: ./start-asr.sh &)
set -euo pipefail
ASR_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "${ASR_DIR}/../.." && pwd)"
BIN="${TRANSCRIBE_BIN:-${ASR_DIR}/transcribe-server}"
PORT="${TRANSCRIBE_PORT:-8091}"
export GIGAAM_CHUNKER="${GIGAAM_CHUNKER:-${ASR_DIR}/chunk_audio.sh}"
export GIGAAM_BIN="${GIGAAM_BIN:-${ASR_DIR}/sherpa-onnx-offline}"
export GIGAAM_MODEL="${GIGAAM_MODEL:-${ASR_DIR}/gigaam/model.int8.onnx}"
export GIGAAM_TOKENS="${GIGAAM_TOKENS:-${ASR_DIR}/gigaam/tokens.txt}"

[[ -x "${BIN}" ]] || { echo "ОШИБКА: нет ${BIN}" >&2; exit 2; }
for f in "${GIGAAM_CHUNKER}" "${GIGAAM_BIN}" "${GIGAAM_MODEL}" "${GIGAAM_TOKENS}"; do
    [[ -e "$f" ]] || { echo "ОШИБКА: нет $f" >&2; exit 2; }
done
command -v ffmpeg >/dev/null || { echo "ОШИБКА: нет ffmpeg в PATH" >&2; exit 2; }

if (exec 3<>"/dev/tcp/127.0.0.1/${PORT}") 2>/dev/null; then
    exec 3<&-; exec 3>&-
    echo "Порт ${PORT} уже занят: сервер, похоже, уже поднят"
    exit 1
fi

export LD_LIBRARY_PATH="${ROOT}/lib:${LD_LIBRARY_PATH:-}"
echo "transcribe-server на порту ${PORT} (gigaam-v4), Ctrl-C для остановки"
exec "${BIN}" --port "${PORT}"
SIDEEOF
    chmod +x "${AI_ASR}/start-asr.sh"
    fi # WITH_GIGAAM

    # Побайтовый итог: что реально уехало в пак (дефолт ~200М,
    # с --with-gigaam ~470М)
    echo "AI-пак по компонентам:"
    [[ -d "${AI_EMBED}" ]] && echo "  embed: $(du -sh "${AI_EMBED}" | awk '{print $1}')"
    [[ -d "${AI_ASR}/tinyasr" ]] && echo "  tinyasr: $(du -sh "${AI_ASR}/tinyasr" | awk '{print $1}')"
    [[ -d "${AI_ASR}/gigaam" ]] && echo "  gigaam: $(du -sh "${AI_ASR}" | awk '{print $1}') (asr целиком)"

    if [[ "${missing}" -eq 0 ]]; then
        echo "AI-пак: собран без предупреждений, $(du -sh "${AI_DIR}" | awk '{print $1}')"
    else
        echo "AI-пак: ЧАСТИЧНО (см. предупреждения выше), $(du -sh "${AI_DIR}" | awk '{print $1}')"
    fi
    return 0
}

if [[ "${WITH_SIDECARS}" -eq 1 ]]; then
    pack_sidecars
else
    echo "AI-пак пропущен (--no-sidecars)"
fi

# qt.conf говорит Qt, где искать библиотеки и плагины рядом с программой
cat > "${PORTABLE_DIR}/qt.conf" <<'EOF'
[Paths]
Prefix=.
Plugins=plugins
EOF

# --------------------------------------------------------------------------
# Скрипт запуска с путями к своим библиотекам
# --------------------------------------------------------------------------

# Пути задаются прямо в скрипте, как того требует портабельная сборка:
# запуск идет из любого каталога, директория определяется по самому скрипту.
# Аргументы пробрасываются: это нужно в том числе для mytetra --control
# (глобальный хоткей клиппера из ОС)
LAUNCHER="${PORTABLE_DIR}/start.sh"

cat > "${LAUNCHER}" <<EOF
#!/usr/bin/env bash
# Запуск портабельной версии MyTetra.
# Пути к библиотекам и плагинам рядом с программой заданы вручную,
# поэтому Qt берется из этой папки, а не из системы

set -e

# Каталог этой папки, работает при запуске из любого места
PORTABLE_DIR="\$(cd "\$(dirname "\${BASH_SOURCE[0]}")" && pwd)"

# Свои библиотеки впереди системных
export LD_LIBRARY_PATH="\${PORTABLE_DIR}/lib:\${LD_LIBRARY_PATH}"

# Плагины Qt (платформа, картинки, иконки)
export QT_PLUGIN_PATH="\${PORTABLE_DIR}/plugins"

# AI-пак heavy-ветки (ai/ рядом с программой). Пути окружением,
# чтобы не менять кодовые дефолты стенда: явное окружение побеждает.
# Свои значения (свой SEMSIDE_URL и т.д.) подхватятся как есть
if [ -d "\${PORTABLE_DIR}/ai" ]; then
    export SEMSIDE_PROBE="\${SEMSIDE_PROBE:-\${PORTABLE_DIR}/ai/embed}"
    export SEMSIDE_URL="\${SEMSIDE_URL:-http://127.0.0.1:8090}"
    export GIGAAM_CHUNKER="\${GIGAAM_CHUNKER:-\${PORTABLE_DIR}/ai/asr/chunk_audio.sh}"
    export GIGAAM_BIN="\${GIGAAM_BIN:-\${PORTABLE_DIR}/ai/asr/sherpa-onnx-offline}"
    export GIGAAM_MODEL="\${GIGAAM_MODEL:-\${PORTABLE_DIR}/ai/asr/gigaam/model.int8.onnx}"
    export GIGAAM_TOKENS="\${GIGAAM_TOKENS:-\${PORTABLE_DIR}/ai/asr/gigaam/tokens.txt}"
fi

exec "\${PORTABLE_DIR}/mytetra" "\$@"
EOF

chmod +x "${LAUNCHER}"

cat > "${PORTABLE_DIR}/PORTABLE.txt" <<'EOF'
MyTetra portable для Linux
==========================
Запуск: ./start.sh

Первый запуск открывает диалог установки: выбирается портабельный
режим (база и настройки рядом с программой) или стандартный.
Конфигов и данных в поставке нет специально, все создается само.

Глобальный хоткей клиппера (пример Ctrl+Q) вешается средствами
рабочего стола на команду:
  /путь/к/start.sh --control --clipboard
MyTetra при этом должна быть запущена.

Сайдкары AI (папка ai/, по умолчанию ~200 МБ: векторизация Q4 +
быстрый tinyasr; точный GigaAM-контур +~270 МБ — только по --with-gigaam):
  векторизация:  ./ai/embed/start-embed.sh (llama-server + Kasya-Q4,
              http://127.0.0.1:8090, CPU; фон: ... &)
              дальше «Индекс» в поиске пересобирает chunks.sqlite
              рядом с базой, Dense-веса докопируются сами;
              без ai/embed поиск работает только по словам (каскад);
  транскрибация-точная (--with-gigaam): ./ai/asr/start-asr.sh (transcribe-server + sherpa +
              GigaAM на http://127.0.0.1:8091; фон: ... &): один движок
              по HTTP для любого UI, проверка — curl'ом
              (POST --data-binary @f.wav .../transcribe?name=f.wav);
              чанкер — системный ffmpeg + awk, python не нужен.
  GIGAAM_URL=http://адрес:8091 — брать расшифровку с HTTP-сервера
              вместо локального прогона (для Wine: указать адрес
              линуксового start-asr.sh).
  быстрая транскрибация: ./ai/asr/tinyasr/tinyasr-cli en-ru-uk.tzf
              silero_vad.onnx file.wav ru (один файл ~6М, модель 37М,
              GPL-3.0, LICENSE рядом; другие языки — .tzf.gz прямо
              из репо tinyasr с того же пина, конвертация не нужна).
Без ai/ программа работает как обычно: поиск по словам,
голос без расшифровки.
EOF

# --------------------------------------------------------------------------
# Итог
# --------------------------------------------------------------------------

VERSION="$(grep -E '^#define APPLICATION_RELEASE_(VERSION|SUBVERSION|MICROVERSION)' \
              "${SOURCE_DIR}/app/src/main.h" | awk '{print $3}' | paste -sd. -)"

echo "Готово. Версия ${VERSION}"
echo "Бинари: mytetra, mimetex (Qt-библиотеки внутри: ${COPIED_LIBS} шт)"
if [[ -d "${PORTABLE_DIR}/ai" ]]; then
    echo "AI-пак: $(du -sh "${PORTABLE_DIR}/ai" | awk '{print $1}')"
fi
if [[ -d "${PORTABLE_DIR}/dicts" ]]; then
    echo "Словари: $(ls "${PORTABLE_DIR}/dicts/"*.dic 2>/dev/null | wc -l) шт"
fi
echo "Содержимое ${PORTABLE_DIR}:"
ls -lh "${PORTABLE_DIR}" | tail -n +2 | awk '{print "  " $9 "  " $5}'
echo "Размер папки: $(du -sh "${PORTABLE_DIR}" | awk '{print $1}')"
echo
echo "Запуск: ${LAUNCHER}"

# --------------------------------------------------------------------------
# Дымовой тест: копия результата с зерном базы, запуск в offscreen.
# Процесс должен жить (GUI без дисплея висит в event loop,
# падение было бы сразу). Зерно кладется только в копию,
# в поставке конфигов и данных нет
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
    ( cd "${SMOKE_DIR}" && QT_QPA_PLATFORM=offscreen timeout 15 ./start.sh >smoke.log 2>&1 ) &
    SMOKE_PID=$!
    sleep 12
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

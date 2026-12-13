#!/bin/sh
# Умная нарезка длинного аудио для полноконтекстных ASR-моделей.
# POSIX-порт стендового chunk_audio.sh (bash + python3) — feat/296:
# поведение 1:1 (те же параметры, те же разрезы, тот же cuts.log),
# внешки только ffmpeg + awk + POSIX-шелл (bash/dash/ash,
# Git Bash, MinGit). python3 НЕ нужен, ffprobe НЕ нужен (длительность
# снимается из stderr ffmpeg), башизмы вычищены.
# Правила VAD GigaAM (склейка пауз 700мс, поля 200мс, фрагменты до 30с)
# сюда НЕ входят — следующим шагом (feat/297) поверх этой механики.
# Логика: цель TARGET (эмпирически куски ~190 сек декодируются чище
# длинных), разрез — в самой длинной паузе внутри окна
# [TARGET-WINDOW, TARGET+HARD_EXTRA]; нет паузы — тянемся вперёд
# до HARD_MAX, совсем нет — вынужденный рез по цели (в лог).
# Использование: chunk_audio.sh input.wav outdir [target=180] [window=30] [hardmax=240]
# Выход: outdir/p_000.wav ... (16k mono) + cuts.log
set -u
IN="$1"; OUT="$2"
TARGET="${3:-180}"
WINDOW="${4:-30}"
HARDMAX="${5:-240}"
MIN_SIL=0.7    # тишина короче не считается паузой
MIN_PIECE=10   # хвост короче клеится к предыдущему куску (см. ниже)

mkdir -p "$OUT"
# Нормализация один раз: ресемплинг seek-отрезков дает гуляющие
# сэмплы на стыках (проверено побайтово), режем уже нормализованное.
# Видео без звуковой дорожки тут же роняет скрипт с понятной ошибкой
# (exit 1): транскрибировать нечего, это не тихий пропуск
NORM="$OUT/_norm.wav"
if ! ffmpeg -v error -y -i "$IN" -ar 16000 -ac 1 -c:a pcm_s16le "$NORM" 2>"$OUT/_norm.err" \
   || [ ! -s "$NORM" ]; then
  echo "ERROR: no audio stream in $IN ($(cat "$OUT/_norm.err" 2>/dev/null | head -c 200))" >&2
  exit 1
fi
# Длительность — из stderr ffmpeg (ffprobe НЕ нужен: на Windows тащить
# второй 110-МБ бинарь ради одной цифры нет смысла). Формат Duration
# стабилен десятилетиями; нет строки — та же честная ошибка
DUR=$(ffmpeg -i "$NORM" 2>&1 | grep -m1 Duration | sed -e 's/.*Duration: //' -e 's/,.*//' | awk -F: '{ print ($1 * 3600) + ($2 * 60) + $3 }')
if [ -z "$DUR" ]; then
  echo "ERROR: cannot probe duration of $IN" >&2
  exit 1
fi
ffmpeg -v info -i "$NORM" -af "silencedetect=noise=-35dB:d=$MIN_SIL" -f null - 2>&1 \
  | grep silencedetect | grep -o -E "silence_(start|end): [0-9.]+" | awk '{print $1, $2}' \
  > "$OUT/_sil.log"
# Разрез выбирается awk-скриптом: самая длинная пауза в окне цели,
# при равной длине — ближе к цели. Было на python3, стало на awk:
# арифметика та же, cuts.log "%.2f" + "# forced cuts: N".
# MIN_PIECE тут — как в оригинале: хвост и так клеится (total всегда
# дописывается ниже как конец последнего куска), отдельной ветки нет
awk -v total="$DUR" -v target="$TARGET" -v window="$WINDOW" -v hardmax="$HARDMAX" '
{ if ($1 == "silence_start:") { ns++; s[ns] = $2 + 0 } else if ($1 == "silence_end:") { ne++; e[ne] = $2 + 0 } }
END {
  n = 0
  for (i = 1; i <= ns; i++) {
    ee = (i <= ne) ? e[i] : total
    if (ee > s[i]) { n++; ps[n] = s[i]; pe[n] = ee }
  }
  cn = 1; c[1] = 0; prev = 0; forced = 0
  while (1) {
    goal = prev + target
    if (total - prev <= target + window) break
    best = -1; bestlen = -1; bestdist = 0
    lo = goal - window; if (prev > lo) lo = prev
    for (i = 1; i <= n; i++) {
      if (ps[i] < goal + window && pe[i] > lo) {
        len = pe[i] - ps[i]; mid = (ps[i] + pe[i]) / 2
        dist = (mid > goal) ? mid - goal : goal - mid
        if (len > bestlen || (len == bestlen && dist < bestdist)) { bestlen = len; bestdist = dist; best = i }
      }
    }
    if (best > 0) { cn++; c[cn] = (ps[best] + pe[best]) / 2 }
    else {
      fwd = 0
      for (i = 1; i <= n; i++) { if (prev < ps[i] && ps[i] <= prev + hardmax) { fwd = i; break } }
      if (fwd > 0) { cn++; c[cn] = (ps[fwd] + pe[fwd]) / 2 }
      else { cn++; c[cn] = goal; forced++ }
    }
    prev = c[cn]
  }
  cn++; c[cn] = total
  for (i = 1; i <= cn; i++) printf "%.2f\n", c[i]
  printf "# forced cuts: %d\n", forced
}
' "$OUT/_sil.log" > "$OUT/cuts.log"
CUTS=$(grep -v '^#' "$OUT/cuts.log")
N=0
for _c in $CUTS; do N=$((N + 1)); done
N=$((N - 1))
if [ "$N" -lt 1 ]; then
  echo "ERROR: no cuts for $IN (cuts.log пуст)" >&2
  exit 1
fi
# Пары (начало, конец) — потоком, без массивов: prev/cur скользят.
# (В оригинале был mapfile + for ((...)), здесь POSIX sh.)
idx=0
prev=""
for cur in $CUTS; do
  if [ -n "$prev" ]; then
    ffmpeg -v error -y -ss "$prev" -to "$cur" -i "$NORM" \
      -c:a copy "$(printf "$OUT/p_%03d.wav" "$idx")"
    idx=$((idx + 1))
  fi
  prev=$cur
done
echo "pieces: $idx, cuts: $CUTS "
grep '^#' "$OUT/cuts.log" || true

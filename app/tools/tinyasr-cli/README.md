# tinyasr-cli — быстрый контур транскрибации (feat/301)

Тонкая C-обёртка над [tinyasr](https://github.com/dkaraush/tinyasr)
(автор — из команды Telegram/VoIP): мелкие многоязычные Zipformer-модели
(~32М gzip), пунктуация, капитализация и word-timestamps из коробки,
стриминг и полный проход по файлу, zero-dependency Rust staticlib.

Замер 2026-12-13 на Пингвинусе (18.5 мин русской речи):
`en-ru-uk`, beam 4 — 18с wall против 92с у GigaAM-v4 CTC,
recall 0.923 против 0.941 (Whisper-эталон). Модель 37М против 231М.

## Лицензия

`tinyasr` (код И модели) — **GPL-3.0-or-later**. Поэтому:

- `tinycli.c` — тоже GPL-3.0-or-later, собранный бинарник
  распространяется только под GPL-3.0;
- в портабле рядом с бинарником обязаны лежать текст GPL-3.0
  (`LICENSE`) и ссылка на исходники апстрима;
- встройка идёт **отдельным процессом** (CLI, позже HTTP как
  transcribe-server): copyleft границу процесса не пересекает,
  лицензия самой MyTetra от этого не меняется.

## Протокол

Вход: `tinyasr-cli model.tzf silero_vad.onnx input.wav|input.raw langs
[beam] [threads]`. Аудио — только готовый PCM: `.wav` (RIFF s16/f32,
моно/стерео→mono) или `.raw` (s16le mono 16kHz). Частота обязана быть
16000: декодирование opus/m4a/mp3 — дело вызывающего (ffmpeg),
отказ громкий (feat/294), тихой каши нет.

Выход: stdout — по одному JSON-массиву слов на строку
(`[{"text","start","end"}...]`, секунды — verbatim `file_next`,
каждая строка = готовый сегмент); stderr — логи; любая проблема —
ненулевой exit + текст в stderr.

Модели качаются не из репо: `en-ru-uk.tzf.gz` + `silero_vad.onnx.gz`
из релиза/репо апстрима, проверяются по размеру после распаковки
(см. `build_portable_linux.sh`).

## Сборка

`build.sh [tinyasr-src] [out]`: cargo собирает `libtinyasr.a`,
gcc — враппер. Пин апстрима `70ba462` (2026-12-12) проверяется
предупреждением. Кросс под Windows — в feat/302 (rustup target
`x86_64-pc-windows-gnu`, staticlib без DLL даже удобнее sherpa).

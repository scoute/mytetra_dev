#ifndef _VOICETRANSCRIPT_H_
#define _VOICETRANSCRIPT_H_

#include <QList>
#include <QString>

// Расшифровки голосовых (feat/281): чистые правила без редактора,
// чтобы гонялись QTest без GUI. Вставка в текст и вложения —
// в AudioFormatter, прогон сайдкаров — в VoiceTranscriptRunner.
// Маркер блоков совпадает с пробой (index_mytetra.py, "[аудио: файл]"):
// повторный chunk пропускет файлы, уже вшитые в текст, по префиксу.

struct VoiceTranscriptSegment
{
    qint64 startMs=-1;
    qint64 endMs=-1;
    QString text;
};


class VoiceTranscript
{

public:

    // Порог вопроса: от этой длительности спрашиваем
    // (целиком / вложить+кратко / отмена), короче — молча блоком
    static const qint64 ASK_THRESHOLD_MS=180000; // 3 мин

    // Страховка при неизвестной длительности: длинный текст
    // тоже через вопрос, даже если плеер длительность не дал
    static const int INLINE_TEXT_LIMIT=4000;

    // Сколько символов уходит в превью заглушки большого файла
    static const int STUB_PREVIEW_LEN=500;

    // Куда класть расшифровку
    enum PlaceDecision
    {
        PlaceInline, // короткая: блок в тексте без вопросов
        PlaceAsk     // длинная: спросить целиком/вложением/отмена
    };

    // Решение по длительности файла и длине текста.
    // durationMs<0 (неизвестна) — решение только по длине текста
    static PlaceDecision decidePlace(qint64 durationMs, int textLength);

    // Весь текст сегментов одной строкой через пробел
    static QString fullText(const QList<VoiceTranscriptSegment> &segments);

    // Имя файла расшифровки рядом с аудио: song.mp3 -> song.transcript.txt
    static QString transcriptFileName(const QString &audioFileName);

    // Обратное: song.transcript.txt -> song.mp3 (пусто если не наше имя)
    // Проверяется только суффикс, существование файла не смотрится
    static bool isTranscriptFileName(const QString &fileName);

    // Диапазон для заголовков: m:ss–m:ss
    static QString formatRange(qint64 startMs, qint64 endMs);

    // Полный inline-блок в текст заметки (HTML для insertHtml):
    // заголовок-маркер + по абзацу на сегмент, withLabels — с
    // диапазоном [m:ss–m:ss], иначе чистый текст (дефолт вкл:
    // поведение до feat/303)
    static QString inlineHtml(const QString &audioFileName,
                              const QList<VoiceTranscriptSegment> &segments,
                              bool withLabels=true);

    // Заглушка большого файла (HTML): строка про вложение,
    // превью и TOC — ссылки-якоря на диапазоны исходника.
    // baseHref — исходная ссылка без фрагмента (voicenote/file/attach,
    // feat/314): якоря держат её схему, иначе клик по TOC вложения
    // играл opus из каталога записи. withLabels выкл — превью
    // без TOC: без меток это мусор
    static QString stubHtml(const QString &baseHref,
                            const QString &audioFileName,
                            const QString &transcriptFile,
                            const QList<VoiceTranscriptSegment> &segments,
                            bool withLabels=true);

    // Текст вложения *.transcript.txt: шапка с движком и файл,
    // дальше сегменты (withLabels — с [m:ss–m:ss], иначе голый текст)
    static QString attachmentText(const QString &audioFileName,
                                  const QString &engine,
                                  const QList<VoiceTranscriptSegment> &segments,
                                  bool withLabels=true);

    // Автотайтл из первых слов расшифровки (maxWords слов).
    // Пусто если текста нет. Решение о подстановке (только при
    // пустом заголовке + подтверждение) — на вызывающей стороне
    static QString suggestTitle(const QList<VoiceTranscriptSegment> &segments,
                                int maxWords=6);

    // Разбор ответа transcribe-server (feat/300): {"segments":[...]}
    // или {"error":"..."}. Чистая функция — гоняется QTest без сервера.
    // broken — тело вообще не по протоколу; serverError — штатный
    // отказ сервера (текст английский, оборачивается tr() вызывающим)
    struct ServerReply
    {
        QList<VoiceTranscriptSegment> segments;
        QString serverError;
        bool broken=false;
    };

    static ServerReply parseServerReply(const QByteArray &body);

};

#endif // _VOICETRANSCRIPT_H_

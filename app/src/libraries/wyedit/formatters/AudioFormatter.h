#ifndef AUDIOFORMATTER_H
#define AUDIOFORMATTER_H

#include <QMediaPlayer>

class OpusPlayer;

#include "Formatter.h"
#include "VoiceBubbleObject.h"
#include "libraries/VoiceTranscript.h"

class QTimer;
class QTextDocument;
class QProgressDialog;
class QNetworkAccessManager;
class QNetworkReply;
class VoiceTranscriptRunner;
class TinyTranscriptRunner;

// Голосовые заметки: запись с микрофона в Opus/MP3, файл
// в каталоге записи, в текст вставляется инлайн-бабл.
// В файле заметки хранится ссылка [voice m:ss], при загрузке
// ссылки превращаются в баблы, при сохранении обратно в ссылки

class AudioFormatter : public Formatter
{
  Q_OBJECT

public:
  AudioFormatter();

  // Рисовальщик баблов, регистрируется в документе редактора
  VoiceBubbleObject *bubbleHandler(void);

  // Состояние воспроизведения для рисовальщика бабла
  void bubblePlaybackState(const QString &href, bool &playing,
                           qint64 &posMs, qint64 &totalMs);

  // Вставить бабл в позицию курсора
  void insertBubble(const QString &href, qint64 durationMs,
                    const QString &fileName);

  // Клик левее зоны кружка переключает, правее мотает.
  // Чистая функция для стенда: ширина бабла и смещение клика
  // от левого края, доля 0..1 на выходе
  enum BubbleClickAction
  {
    BubbleClickToggle,
    BubbleClickSeek
  };

  static BubbleClickAction bubbleClickAction(qreal bubbleWidth, qreal offsetX,
                                             qreal &seekFraction);

  // Заменить голосовые ссылки живого документа баблами.
  // Вызывается после загрузки текста, до сброса modified
  void materializeBubbles(void);

  // HTML для сохранения: баблы подменены ссылками.
  // Живой документ не трогается
  QString exportHtml(void);

public slots:

  void onMicRecordClicked(void);

  // Клик по баблу в тексте: по кружку play/pause,
  // по полосе правее мотает. Точка в координатах документа
  void onBubbleClicked(const QString &href, const QPointF &docPoint);

  // Контекстное меню на голосовой ссылке или бабле
  void onPlayVoiceClicked(void);
  void onMakeRangeLinkClicked(void);
  void onTranscribeVoiceClicked(void);
  void onShowOriginalBubbleClicked(void);

  // Мигает ли бабл в позиции (для рисовальщика)
  bool isBubbleFlashing(int pos) const;
  void onRenameVoiceClicked(void);
  void onMoveVoiceClicked(void);
  void onDeleteVoiceClicked(void);

private slots:

  void onVoiceTick(void);
  void onVoiceStateChanged(QMediaPlayer::State state);

  // Финал собственного Opus-проигрывателя бабла
  void onOpusVoiceFinished(void);

private:

  // Переименовать файл голосовой заметки: санитизация имени,
  // коллизии, QFile::rename. Возвращает новый href, пусто при
  // отказе (причина в error). То же имя не отказ: возвращается
  // старый href. Статика чтобы стенд гонял без редактора
  static QString renameVoiceFile(const QString &workDir,
                                 const QString &oldHref,
                                 const QString &stem,
                                 QString *error);

  // Переложить файл голосовой заметки в каталог другой записи.
  // Имя сохраняется, при коллизии свободное (суффикс -2, -3...).
  // Возвращает новый href, пусто при отказе (причина в error).
  // Тот же каталог не отказ: возвращается старый href, файл
  // не трогается. Статика чтобы стенд гонял без редактора
  static QString moveVoiceFileToDir(const QString &srcDir,
                                    const QString &oldHref,
                                    const QString &dstDir,
                                    QString *error);

  // Вставка готовой расшифровки: короткая — блоком,
  // длинная — целиком, вложением+заглушкой или отмена.
  // hideSecret — вставлять закрашенной как секрет.
  // Ложь при отказе пользователя или ошибке записи
  bool insertTranscript(const QString &href,
                         const QList<VoiceTranscriptSegment> &segments,
                         qint64 durationMs,
                         bool hideSecret=false);

  // Закрасить диапазон как секрет, не трогая явные ссылки html
  // (TOC и файл в стабе расшифровки): у них свой anchorHref,
  // затирать его секретом нельзя. Статика чтобы стенд гонял
  // без редактора
  static void hideRangeAsSecret(QTextDocument *doc, int from, int to);

  // Дописать голосовую ссылку в конец чужого text.html (закрытая
  // заметка правится напрямую, мимо редактора). Ложь при отказе
  // (причина в error). Файла нет: создается минимальный каркас.
  // noteId — ид дописываемой заметки: прямая запись обязана тронуть
  // сайдкар (touchNote теми же байтами, fix/628), иначе в манифест
  // уедет старый хеш, а в pull новые байты — пир упадет с hash mismatch
  static bool appendVoiceLinkToTextFile(const QString &textFileName,
                                        const QString &noteId,
                                        const QString &href,
                                        qint64 durationMs,
                                        QString *error);

  // Длительность голосовой ссылки из живого документа: у бабла
  // из свойств, у сырой ссылки парсингом текста. 0 если не
  // разобралась
  qint64 voiceDurationUnderCursor(const QString &href) const;

  // Ссылка или бабл под курсором, пусто если курсор не на голосовой
  QString voiceHrefUnderCursor(void) const;

  // Единый диалог аудио-тега (вариант A) + вставка результата:
  // отрезок правит свой бабл на месте, новый — отдельным баблом
  // рядом, файл — целым баблом. false — отмена пользователем
  bool openAudioTagAndInsert(const QString &href);

  // Расшифровка целого файла без диалога: мини-прогресс,
  // по готовности вставка (блок или вложение+заглушка).
  // hideSecret — вставленное закрасить как секрет.
  // engine — "fast"/"accurate" уже решенный вызывающей стороной
  // (микрофон — свой движок, ручная — выбор из окна)
  void transcribeWholeAndInsert(const QString &href,
                                qint64 durationMs,
                                bool hideSecret,
                                const QString &engine);

  // HTTP-ветка transcribeWholeAndInsert (feat/300): чтение файла
  // и POST на transcribe-server. Отказы — через onTranscribeFailed,
  // вставка — через onTranscribeFinished (те же, что у раннера)
  void transcribeViaHttp(const QString &serverUrl,
                         const QString &audioPath);

  // Быстрый контур (feat/302): tinyasr-cli локально, без чанкера.
  // Отказы/вставка — те же onTranscribeFailed/onTranscribeFinished
  void transcribeViaTiny(const QString &audioPath);

  // Выделить весь текст ссылки под курсором. Ложь если не на ссылке
  bool selectVoiceLinkRange(const QString &href);

  // Выделить бабл под курсором. Ложь если курсор не на бабле
  bool selectVoiceBubbleRange(const QString &href);

  // Позиция бабла со ссылкой в документе, -1 если нет
  int findBubblePos(const QString &href) const;

  // Есть ли баблы в документе
  bool documentHasBubbles(void) const;

  // Остановить воспроизведение и погасить активный бабл
  void stopVoicePlayback(void);

  VoiceBubbleObject *bubbleObject;

  QMediaPlayer *voicePlayer=nullptr;

  // Собственный Opus-проигрыватель для .opus: бэкенд Qt opus
  // на Windows/Wine не умеет, здесь декодер свой
  OpusPlayer *opusVoicePlayer=nullptr;
  QTimer *voiceTick=nullptr;
  QString activeHref;
  bool wasPlaying=false;

  // Активный отрезок #t=start,end (feat/274): пусто — весь файл.
  // Ставится при старте воспроизведения ссылки с диапазоном,
  // чистится вместе с activeHref
  bool activeRangeHas=false;
  qint64 activeRangeStartMs=0;
  qint64 activeRangeEndMs=0;

  // Headless-расшифровка (мини-прогресс без диалога тега):
  // прогон, его окно и параметры вставки
  VoiceTranscriptRunner *transcribeRunner=nullptr;
  TinyTranscriptRunner *transcribeTiny=nullptr;
  QNetworkAccessManager *transcribeNet=nullptr;
  QNetworkReply *transcribeReply=nullptr;
  QTimer *transcribeHttpTimeout=nullptr;
  QProgressDialog *transcribeProgress=nullptr;
  QString transcribeHref;
  qint64 transcribeDurationMs=0;
  bool transcribeHideSecret=false;

  // Движок активного прогона (метка для шапки *.transcript.txt):
  // tinyasr / gigaam-v4 / gigaam-v4 (HTTP-сервер тоже GigaAM)
  QString transcribeEngine;

  // Подсветка-флеш найденного бабла (показать исходник): позиция
  // в документе, -1 — нет. Гасится таймером, см. onFlashTimeout
  int flashBubblePos=-1;

private slots:

  void onFlashTimeout(void);

  // Headless-расшифровка: прогресс, итог, отказ, отмена.
  // Убрать окно и прибить прогон — один путь для всех исходов.
  // HTTP-ветка (GIGAAM_URL задан): POST аудио на transcribe-server,
  // отмена — abort reply, таймаут 30 мин (как лимит волн)
  void finishTranscribeUi(void);
  void onTranscribeProgress(int done, int total);
  void onTranscribeFinished(const QList<VoiceTranscriptSegment> &segments);
  void onTranscribeFailed(const QString &message);
  void onTranscribeCancelled(void);
  void onTranscribeHttpFinished(void);
  void onTranscribeHttpTimeout(void);
};

#endif // AUDIOFORMATTER_H

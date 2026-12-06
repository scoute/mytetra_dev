#ifndef _VOICERANGEDIALOG_H_
#define _VOICERANGEDIALOG_H_

#include <QDialog>

class QComboBox;
class QTimeEdit;
class QLabel;
class QPushButton;
class QMediaPlayer;

// Диалог ссылки на отрезок аудио (feat/274): файл из каталога записи,
// начало и конец (ч:мм:сс.мс), проверка прослушиванием. Возвращает
// href вида "voicenote://lecture.opus#t=120000,300000" — он играет
// только отрезок и в бабле, и в диалоге плеера
class VoiceRangeDialog : public QDialog
{
    Q_OBJECT

public:

    // presetHref — базовый href без фрагмента (voicenote://файл
    // из каталога записи или file:// внешнего файла), presetStartMs/
    // presetEndMs — предвыбранный диапазон (<0 — нет)
    explicit VoiceRangeDialog(const QString &workDir,
                              const QString &presetHref=QString(),
                              qint64 presetStartMs=-1,
                              qint64 presetEndMs=-1,
                              QWidget *parent=nullptr);
    ~VoiceRangeDialog(void) override;

    // Итоговый href (с #t=...), пусто если диалог не принят
    QString rangeHref(void) const;

    // Базовый href без диапазона (файл как выбран: voicenote:// или
    // file:// для ручного переноса — combo хранит готовые href)
    QString baseHref(void) const;

    qint64 startMs(void) const;
    qint64 endMs(void) const;

private slots:

    void onFileChanged(int index);
    void onPreviewClicked(void);
    void onDurationChanged(qint64 durationMs);
    void onRangeEdited(void);

private:

    // Длительность выбранного файла, -1 если еще не известна.
    // Плеер грузит медиа асинхронно: OK доступен после загрузки
    qint64 probedDurationMs(void) const;

    QString workDir;
    QComboBox *fileCombo;
    QTimeEdit *startEdit;
    QTimeEdit *endEdit;
    QLabel *durationLabel;
    QPushButton *previewButton;
    QPushButton *okButton;
    QPushButton *cancelButton;
    QMediaPlayer *probePlayer;
    qint64 probedMs;
    bool endTouched;
};

#endif /* _VOICERANGEDIALOG_H_ */

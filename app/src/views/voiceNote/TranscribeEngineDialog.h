#ifndef _TRANSCRIBEENGINEDIALOG_H_
#define _TRANSCRIBEENGINEDIALOG_H_

#include <QDialog>
#include <QString>

class QRadioButton;

// Выбор движка ручной расшифровки (feat/311): небольшое модальное
// окно с двумя радио. Начальная позиция — запомненная отдельно
// от микрофона (voiceNoteTranscribeChoice), недоступный движок
// погашен. Отмена — пустая строка, а не молчаливый дефолт

class TranscribeEngineDialog : public QDialog
{
    Q_OBJECT

public:

    explicit TranscribeEngineDialog(QWidget *parent=nullptr);

    // Выбранный движок по радиокнопкам ("fast"/"accurate")
    QString selectedEngine(void) const;

    // Показать выбор и запомнить: возврат движка или пусто (отмена)
    static QString askEngine(QWidget *parent=nullptr);

private:

    QRadioButton *fastRadio=nullptr;
    QRadioButton *accurateRadio=nullptr;
};

#endif // _TRANSCRIBEENGINEDIALOG_H_

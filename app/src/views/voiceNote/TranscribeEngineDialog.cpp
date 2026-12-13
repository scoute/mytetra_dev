// Выбор движка ручной расшифровки (feat/311): два радио + OK/Cancel.
// Память отдельная от микрофона: микрофонный движок — для
// авто-расшифровки после записи, этот — для ручной (ПКМ/плеер).

#include <QButtonGroup>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QRadioButton>
#include <QVBoxLayout>

#include "views/voiceNote/TranscribeEngineDialog.h"
#include "libraries/AppContext.h"
#include "libraries/TinyTranscriptRunner.h"
#include "libraries/VoiceTranscriptRunner.h"
#include "models/appConfig/AppConfig.h"
#include "models/appConfig/AppConfigServices.h"


TranscribeEngineDialog::TranscribeEngineDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Transcribe audio"));
    setModal(true);

    QVBoxLayout *layout=new QVBoxLayout(this);

    fastRadio=new QRadioButton(tr("Fast (tinyasr, seconds)"), this);
    accurateRadio=new QRadioButton(tr("Accurate (GigaAM, minutes)"), this);

    // Недоступный движок погашен, а не прячется: видно что есть,
    // понятно почему нельзя (нет файлов сайдкара)
    if(!TinyTranscriptRunner::isAvailable())
    {
        fastRadio->setEnabled(false);
        fastRadio->setToolTip(tr("tinyasr files not found"));
    }
    if(!VoiceTranscriptRunner::isAvailable())
    {
        accurateRadio->setEnabled(false);
        accurateRadio->setToolTip(tr("GigaAM files not found"));
    }

    QButtonGroup *group=new QButtonGroup(this);
    group->addButton(fastRadio, 0);
    group->addButton(accurateRadio, 1);

    // Начальная позиция — запомненная; запомнен недоступен —
    // встаем на доступный, а не на пустоту
    const QString remembered=AppContext::instance().appConfig()
        ->servicesSection()->get_voiceNoteTranscribeChoice();
    if(remembered==QStringLiteral("accurate") && accurateRadio->isEnabled())
        accurateRadio->setChecked(true);
    else if(fastRadio->isEnabled())
        fastRadio->setChecked(true);
    else
        accurateRadio->setChecked(true);

    layout->addWidget(fastRadio);
    layout->addWidget(accurateRadio);

    // Метки времени (feat/315): начальная позиция — общая
    // voiceNoteTimeLabels, как у микрофона. Применяется по OK
    // вместе с движком (см. askEngine), отмена ничего не трогает
    timeLabelsCheck=new QCheckBox(tr("Time labels"), this);
    timeLabelsCheck->setChecked(AppContext::instance().appConfig()
        ->servicesSection()->get_voiceNoteTimeLabels());
    layout->addWidget(timeLabelsCheck);

    QDialogButtonBox *buttons=new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}


QString TranscribeEngineDialog::selectedEngine(void) const
{
    return accurateRadio->isChecked() ? QStringLiteral("accurate")
                                      : QStringLiteral("fast");
}


bool TranscribeEngineDialog::isTimeLabels(void) const
{
    return timeLabelsCheck!=nullptr && timeLabelsCheck->isChecked();
}


QString TranscribeEngineDialog::askEngine(QWidget *parent)
{
    TranscribeEngineDialog dlg(parent);

    if(dlg.exec()!=QDialog::Accepted)
        return QString();

    const QString engine=dlg.selectedEngine();
    AppContext::instance().appConfig()
        ->servicesSection()->set_voiceNoteTranscribeChoice(engine);
    AppContext::instance().appConfig()
        ->servicesSection()->set_voiceNoteTimeLabels(dlg.isTimeLabels());
    return engine;
}

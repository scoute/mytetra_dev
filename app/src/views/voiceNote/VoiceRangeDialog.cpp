#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QComboBox>
#include <QTimeEdit>
#include <QLabel>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QMediaPlayer>
#include <QTime>
#include <QDir>
#include <QFileInfo>
#include <QUrl>

#include "libraries/VoiceNoteHelper.h"
#include "views/voiceNote/VoicePlayerDialog.h"

#include "VoiceRangeDialog.h"


// Ссылка на отрезок аудио: файл из каталога записи, начало и конец.
// Точность — миллисекунды (как у плееров), на практике упирается
// в кодек (opus почти сэмпл-точный, mp3 — десятки миллисекунд)
VoiceRangeDialog::VoiceRangeDialog(const QString &workDir,
                                   const QString &presetHref,
                                   qint64 presetStartMs,
                                   qint64 presetEndMs,
                                   QWidget *parent) : QDialog(parent),
    workDir(workDir),
    probedMs(-1),
    endTouched(false)
{
    setWindowTitle(tr("Audio segment link"));
    setModal(true);

    fileCombo=new QComboBox(this);
    startEdit=new QTimeEdit(this);
    endEdit=new QTimeEdit(this);
    durationLabel=new QLabel(tr("Duration: unknown"), this);
    previewButton=new QPushButton(tr("Preview"), this);
    previewButton->setEnabled(false);

    startEdit->setDisplayFormat(QStringLiteral("m:ss.zzz"));
    endEdit->setDisplayFormat(QStringLiteral("m:ss.zzz"));

    // Файлы каталога записи голосовыми ссылками (синкаемые,
    // относительные). file:// для ручного переноса: если предвыбран
    // внешний файл, он добавляется отдельным пунктом, остальное —
    // как было
    const QStringList files=VoiceNoteHelper::audioFileNames(workDir);
    int presetIndex=-1;

    for(const QString &fileName : files)
    {
        const QString href=VoiceNoteHelper::makeHref(fileName);
        fileCombo->addItem(fileName, href);

        if(!presetHref.isEmpty() && href==presetHref)
            presetIndex=fileCombo->count()-1;
    }

    if(presetIndex<0 && !presetHref.isEmpty() &&
       presetHref.startsWith(QStringLiteral("file://")))
    {
        const QString localPath=VoiceNoteHelper::localPathFromHref(presetHref);

        if(!localPath.isEmpty())
        {
            fileCombo->addItem(QFileInfo(localPath).fileName()+
                               tr(" (external file)"), presetHref);
            presetIndex=fileCombo->count()-1;
        }
    }

    if(presetIndex>=0)
        fileCombo->setCurrentIndex(presetIndex);

    if(presetStartMs>=0)
        startEdit->setTime(QTime(0, 0).addMSecs(presetStartMs));

    if(presetEndMs>presetStartMs)
    {
        endEdit->setTime(QTime(0, 0).addMSecs(presetEndMs));
        endTouched=true;
    }

    QFormLayout *formLayout=new QFormLayout();
    formLayout->addRow(tr("File:"), fileCombo);
    formLayout->addRow(tr("Start:"), startEdit);
    formLayout->addRow(tr("End:"), endEdit);

    QHBoxLayout *previewLayout=new QHBoxLayout();
    previewLayout->addWidget(durationLabel, 1);
    previewLayout->addWidget(previewButton);

    // Кнопки через QDialogButtonBox: OK/Cancel переводятся системным
    // qt_XX.qm за языком интерфейса (см. fix/642), свои tr не нужны
    QDialogButtonBox *buttonBox=new QDialogButtonBox(QDialogButtonBox::Ok |
                                                    QDialogButtonBox::Cancel,
                                                    this);
    okButton=buttonBox->button(QDialogButtonBox::Ok);
    cancelButton=buttonBox->button(QDialogButtonBox::Cancel);
    okButton->setDefault(true);
    okButton->setEnabled(false);

    QHBoxLayout *buttonLayout=new QHBoxLayout();
    buttonLayout->addStretch(1);
    buttonLayout->addWidget(buttonBox);

    QVBoxLayout *centralLayout=new QVBoxLayout(this);
    centralLayout->addLayout(formLayout);
    centralLayout->addLayout(previewLayout);
    centralLayout->addLayout(buttonLayout);
    setLayout(centralLayout);

    probePlayer=new QMediaPlayer(this);

    connect(fileCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this,     &VoiceRangeDialog::onFileChanged);
    connect(startEdit, &QTimeEdit::timeChanged,
            this,      &VoiceRangeDialog::onRangeEdited);
    connect(endEdit, &QTimeEdit::timeChanged,
            this,     &VoiceRangeDialog::onRangeEdited);
    connect(previewButton, &QPushButton::clicked,
            this,          &VoiceRangeDialog::onPreviewClicked);
    connect(probePlayer, &QMediaPlayer::durationChanged,
            this,        &VoiceRangeDialog::onDurationChanged);
    connect(okButton, &QPushButton::clicked,
            this,     &VoiceRangeDialog::accept);
    connect(cancelButton, &QPushButton::clicked,
            this,         &VoiceRangeDialog::reject);

    onFileChanged(fileCombo->currentIndex());
}


VoiceRangeDialog::~VoiceRangeDialog(void)
{
}


QString VoiceRangeDialog::baseHref(void) const
{
    return fileCombo->currentData().toString();
}


qint64 VoiceRangeDialog::startMs(void) const
{
    return static_cast<qint64>(startEdit->time().msecsSinceStartOfDay());
}


qint64 VoiceRangeDialog::endMs(void) const
{
    return static_cast<qint64>(endEdit->time().msecsSinceStartOfDay());
}


QString VoiceRangeDialog::rangeHref(void) const
{
    return VoiceNoteHelper::makeRangeHref(baseHref(), startMs(), endMs());
}


qint64 VoiceRangeDialog::probedDurationMs(void) const
{
    return probedMs;
}


void VoiceRangeDialog::onFileChanged(int index)
{
    Q_UNUSED(index);

    probedMs=-1;
    endTouched=false;
    durationLabel->setText(tr("Duration: unknown"));
    previewButton->setEnabled(false);
    onRangeEdited();

    const QString href=baseHref();
    const QString filePath=VoiceNoteHelper::resolveFilePath(workDir, href);

    if(!filePath.isEmpty())
        probePlayer->setMedia(QUrl::fromLocalFile(filePath));
}


void VoiceRangeDialog::onDurationChanged(qint64 durationMs)
{
    probedMs=durationMs;

    // Формат под длину: часовые лекции — ч:мм:сс.мс, короткие —
    // м:сс.мс (иначе "5 секунд" легко набрать как "5 минут")
    const QString fmt=durationMs>=3600000 ? QStringLiteral("H:mm:ss.zzz")
                                          : QStringLiteral("m:ss.zzz");
    startEdit->setDisplayFormat(fmt);
    endEdit->setDisplayFormat(fmt);

    durationLabel->setText(tr("Duration: %1").arg(VoiceNoteHelper::formatDuration(durationMs)));

    // Конец по умолчанию — весь файл (пока пользователь не трогал)
    if(!endTouched && durationMs>0)
    {
        endEdit->blockSignals(true);
        endEdit->setTime(QTime(0, 0).addMSecs(durationMs));
        endEdit->blockSignals(false);
    }

    previewButton->setEnabled(durationMs>0);
    onRangeEdited();
}


void VoiceRangeDialog::onRangeEdited(void)
{
    if(sender()==endEdit)
        endTouched=true;

    // OK только на валидном отрезке в пределах файла (если
    // длительность уже известна; иначе проверка по факту игры)
    const qint64 start=startMs();
    const qint64 end=endMs();
    bool ok=start>=0 && end>start;

    if(ok && probedMs>0)
        ok=end<=probedMs;

    okButton->setEnabled(ok && !baseHref().isEmpty());
}


void VoiceRangeDialog::onPreviewClicked(void)
{
    const QString href=baseHref();
    const QString filePath=VoiceNoteHelper::resolveFilePath(workDir, href);

    if(filePath.isEmpty())
        return;

    // Кламп для проверки: старт за концом файла иначе прыгает в EOF
    // и выглядит сломанным (валидация OK при этом строгая, без клампа)
    qint64 start=startMs();

    if(probedMs>0)
        start=qBound(0LL, start, probedMs-1);

    VoicePlayerDialog player(filePath, fileCombo->currentText(), this);
    player.setRange(start, endMs());
    player.exec();
}

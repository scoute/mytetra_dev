#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QFileInfo>
#include <QUrl>
#include <QDebug>
#include <QMediaPlayer>
#include <QMediaContent>

#include "libraries/OpusPlayer.h"

#include "VoicePlayerDialog.h"
#include "libraries/VoiceNoteHelper.h"


VoicePlayerDialog::VoicePlayerDialog(const QString &filePath, const QString &title,
                                     QWidget *parent) : QDialog(parent),
    totalMs(0),
    opusPlayer(nullptr),
    useOpusPlayer(false),
    rangeHas(false),
    rangeStartMs(0),
    rangeEndMs(0)
{
    setWindowTitle(tr("Voice note"));
    setModal(true);

    titleLabel=new QLabel(title, this);
    playButton=new QPushButton(tr("Play"), this);
    playButton->setCheckable(true);
    positionSlider=new QSlider(Qt::Horizontal, this);
    timeLabel=new QLabel(VoiceNoteHelper::formatDuration(0), this);
    statusLabel=new QLabel(this);
    closeButton=new QPushButton(tr("Close"), this);

    QHBoxLayout *playerLayout=new QHBoxLayout();
    playerLayout->addWidget(playButton);
    playerLayout->addWidget(positionSlider, 1);
    playerLayout->addWidget(timeLabel);

    QVBoxLayout *centralLayout=new QVBoxLayout(this);
    centralLayout->addWidget(titleLabel);
    centralLayout->addLayout(playerLayout);
    centralLayout->addWidget(statusLabel);
    centralLayout->addWidget(closeButton);
    setLayout(centralLayout);

    // .opus играет собственный декодер: бэкенд Qt его нигде,
    // кроме Linux, не умеет. Остальное играет бэкенд как раньше
    useOpusPlayer=filePath.endsWith(QStringLiteral(".opus"), Qt::CaseInsensitive);

    player=new QMediaPlayer(this);

    connect(playButton, &QPushButton::toggled,
            this,        &VoicePlayerDialog::onPlayToggled);

    if(useOpusPlayer)
    {
        opusPlayer=new OpusPlayer(this);

        connect(opusPlayer, &OpusPlayer::positionChanged,
                this,       &VoicePlayerDialog::onPositionChanged);
        connect(opusPlayer, &OpusPlayer::durationChanged,
                this,       &VoicePlayerDialog::onDurationChanged);
        connect(opusPlayer, &OpusPlayer::finished,
                this,       &VoicePlayerDialog::onOpusFinished);
    }
    else
    {
        connect(player, &QMediaPlayer::positionChanged,
                this,   &VoicePlayerDialog::onPositionChanged);
        connect(player, &QMediaPlayer::durationChanged,
                this,   &VoicePlayerDialog::onDurationChanged);
        connect(player, QOverload<QMediaPlayer::State>::of(&QMediaPlayer::stateChanged),
                this,   &VoicePlayerDialog::onStateChanged);
        connect(player, &QMediaPlayer::mediaStatusChanged,
                this,   &VoicePlayerDialog::onMediaStatusChanged);
        connect(player, QOverload<QMediaPlayer::Error>::of(&QMediaPlayer::error),
                this,   &VoicePlayerDialog::onPlayerError);
    }
    connect(positionSlider, &QSlider::sliderMoved,
            this,           &VoicePlayerDialog::onSliderMoved);
    connect(closeButton, &QPushButton::clicked,
            this,        &VoicePlayerDialog::accept);

    // Диагностика пути: абсолютный, размер, читаемость
    const QString absolutePath=QFileInfo(filePath).absoluteFilePath();
    const QFileInfo checkFile(absolutePath);
    qDebug() << "VoicePlayer file" << absolutePath
             << "exists" << checkFile.isFile()
             << "size" << checkFile.size()
             << "readable" << checkFile.isReadable();

    if(!checkFile.isFile())
    {
        timeLabel->setText(tr("File not found"));
        playButton->setEnabled(false);
        positionSlider->setEnabled(false);
        return;
    }

    if(useOpusPlayer)
    {
        if(!opusPlayer->setFile(absolutePath))
        {
            timeLabel->setText(tr("Can not open file"));
            playButton->setEnabled(false);
            positionSlider->setEnabled(false);
            return;
        }
    }
    else
        player->setMedia(QUrl::fromLocalFile(absolutePath));
}


QString VoicePlayerDialog::formatTime(qint64 ms, qint64 totalMs)
{
    return VoiceNoteHelper::formatDuration(ms)+
           QStringLiteral(" / ")+
           VoiceNoteHelper::formatDuration(totalMs);
}


void VoicePlayerDialog::setRange(qint64 startMs, qint64 endMs)
{
    if(startMs<0 || endMs<=startMs)
        return;

    rangeHas=true;
    rangeStartMs=startMs;
    rangeEndMs=endMs;

    setWindowTitle(tr("Voice note")+QStringLiteral(" ")+rangeTitle(startMs, endMs));
}


QString VoicePlayerDialog::rangeTitle(qint64 startMs, qint64 endMs)
{
    return VoiceNoteHelper::linkTextRange(startMs, endMs);
}


void VoicePlayerDialog::onPlayToggled(bool checked)
{
    // Стартовая позиция: начало отрезка, если позиция вне его
    // (пауза внутри отрезка продолжается с места, повтор после
    // конца — с начала отрезка, а не файла)
    auto startPosition = [&]() -> qint64
    {
        const qint64 pos = useOpusPlayer ? opusPlayer->positionMs() : player->position();

        if(rangeHas && (pos<rangeStartMs-500 || pos>=rangeEndMs))
            return rangeStartMs;

        if(!rangeHas && totalMs>0 && pos>=totalMs-200)
            return 0;

        return pos;
    };

    if(useOpusPlayer)
    {
        if(checked)
        {
            playButton->setText(tr("Pause"));
            opusPlayer->setPosition(startPosition());
            opusPlayer->play();
        }
        else
        {
            playButton->setText(tr("Play"));
            opusPlayer->pause();
        }

        return;
    }

    qDebug() << "VoicePlayer play toggled" << checked
             << "pos" << player->position() << "total" << totalMs
             << "state" << player->state() << "mediaStatus" << player->mediaStatus();

    if(checked)
    {
        playButton->setText(tr("Pause"));
        player->setPosition(startPosition());
        player->play();
    }
    else
    {
        playButton->setText(tr("Play"));
        player->pause();
    }
}


void VoicePlayerDialog::onOpusFinished(void)
{
    // Доиграло до конца: кнопка снова Play, ползунок в начало.
    // Зеркало ветки StoppedState ниже, только через свой плеер
    playButton->blockSignals(true);
    playButton->setChecked(false);
    playButton->blockSignals(false);
    playButton->setText(tr("Play"));

    positionSlider->blockSignals(true);
    positionSlider->setValue(0);
    positionSlider->blockSignals(false);
    timeLabel->setText(formatTime(0, totalMs));
}


void VoicePlayerDialog::onPositionChanged(qint64 positionMs)
{
    if(!positionSlider->isSliderDown())
        positionSlider->setValue(static_cast<int>(positionMs));

    timeLabel->setText(formatTime(positionMs, totalMs));

    // Конец отрезка: пауза как в конце файла (кнопка снова Play,
    // повторный запуск встанет на начало отрезка сам)
    if(rangeHas && positionMs>=rangeEndMs)
    {
        if(useOpusPlayer)
            opusPlayer->pause();
        else
            player->pause();

        playButton->blockSignals(true);
        playButton->setChecked(false);
        playButton->blockSignals(false);
        playButton->setText(tr("Play"));
    }
}


void VoicePlayerDialog::onDurationChanged(qint64 durationMs)
{
    totalMs=durationMs;
    positionSlider->setRange(0, static_cast<int>(durationMs));
    timeLabel->setText(formatTime(0, totalMs));
}


void VoicePlayerDialog::onStateChanged(QMediaPlayer::State state)
{
    qDebug() << "VoicePlayer state" << state << "pos" << player->position();

    // Доиграло до конца: кнопка снова Play, ползунок в начало.
    // Сбрасывается только интерфейс: pause и setPosition в этом
    // месте роняют повторный запуск на части бэкендов. Позиция
    // плеера остается в конце, перед play мотается явно
    if(state==QMediaPlayer::StoppedState && playButton->isChecked())
    {
        playButton->blockSignals(true);
        playButton->setChecked(false);
        playButton->blockSignals(false);
        playButton->setText(tr("Play"));

        positionSlider->blockSignals(true);
        positionSlider->setValue(0);
        positionSlider->blockSignals(false);
        timeLabel->setText(formatTime(0, totalMs));
    }
}


void VoicePlayerDialog::onMediaStatusChanged(QMediaPlayer::MediaStatus status)
{
    qDebug() << "VoicePlayer media status" << status << player->errorString();

    // Битый или неподдержанный файл: причина вместо тишины
    if(status==QMediaPlayer::InvalidMedia || status==QMediaPlayer::NoMedia)
    {
        if(player->error()!=QMediaPlayer::NoError)
            statusLabel->setText(player->errorString());
        else
            statusLabel->setText(tr("Can not open file"));

        playButton->setEnabled(false);
        positionSlider->setEnabled(false);
    }
    else if(status==QMediaPlayer::LoadedMedia || status==QMediaPlayer::BufferedMedia)
        statusLabel->clear();
}


void VoicePlayerDialog::onPlayerError(QMediaPlayer::Error error)
{
    Q_UNUSED(error);

    qDebug() << "VoicePlayer error" << player->errorString();
    statusLabel->setText(player->errorString());

    playButton->setEnabled(false);
    positionSlider->setEnabled(false);

    if(playButton->isChecked())
    {
        playButton->blockSignals(true);
        playButton->setChecked(false);
        playButton->blockSignals(false);
    }

    playButton->setText(tr("Play"));
}


void VoicePlayerDialog::onSliderMoved(int positionMs)
{
    if(useOpusPlayer)
        opusPlayer->setPosition(positionMs);
    else
        player->setPosition(positionMs);
}

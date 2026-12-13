#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QComboBox>
#include <QTimeEdit>
#include <QCheckBox>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QFrame>
#include <QShortcut>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QStyleOption>
#include <QFileInfo>
#include <QDir>
#include <QUrl>
#include <QTime>
#include <QHash>
#include <QMenu>
#include <QCursor>
#include <QInputDialog>
#include <QLineEdit>
#include <QMediaPlayer>
#include <QtMath>
#include <QDebug>

#include "libraries/OpusPlayer.h"
#include "libraries/OpusFileReader.h"
#include "libraries/AppContext.h"
#include "models/appConfig/AppConfig.h"
#include "models/appConfig/AppConfigStorage.h"
#include "libraries/audio/PlaylistStorage.h"
#include "libraries/VoiceNoteHelper.h"
#include "libraries/VoiceTranscriptRunner.h"
#include "libraries/TinyTranscriptRunner.h"
#include "views/voiceNote/TranscribeEngineDialog.h"

#include "AudioTagDialog.h"


WaveStrip::WaveStrip(QWidget *parent) : QWidget(parent),
    totalMs(0),
    posMs(0),
    segHas(false),
    segStartMs(0),
    segEndMs(0),
    viewFull(true),
    viewStartMs(0),
    viewEndMs(0)
{
    setMinimumHeight(86);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setCursor(Qt::PointingHandCursor);
    setBackgroundRole(QPalette::Base);
    setAutoFillBackground(true);
}


// Полная длительность файла, мс (<=0 — нет данных)
void WaveStrip::setTotal(qint64 total)
{
    totalMs=total;
    update();
}


// Текущая позиция, мс
void WaveStrip::setPosition(qint64 pos)
{
    posMs=pos;
    update();
}


// Границы отрезка, мс; has=false — отрезок не задан
void WaveStrip::setSegment(bool has, qint64 startMs, qint64 endMs)
{
    segHas=has;
    segStartMs=startMs;
    segEndMs=endMs;
    update();
}


// Пики файла для волны: mins/maxs — диапазон сэмплов (-1..1)
// по корзинам всего файла. Пусто — волны нет
void WaveStrip::setPeaks(const QVector<float> &mins, const QVector<float> &maxs)
{
    peakMins=mins;
    peakMaxs=maxs;
    update();
}


// Волны нет (не-opus так и живут)
void WaveStrip::clearPeaks(void)
{
    peakMins.clear();
    peakMaxs.clear();
    update();
}


bool WaveStrip::hasPeaks(void) const
{
    return !peakMins.isEmpty() && peakMins.size()==peakMaxs.size();
}


// Пики .opus для волны: полный проход собственным ридером на 8 кГц.
// Долгие файлы режутся лимитом: синхронный проход в UI-нити,
// голосовые короткие, лекциям — потоки в следующий раз
bool WaveStrip::computeOpusPeaks(const QString &filePath, int buckets,
                                 QVector<float> &mins, QVector<float> &maxs,
                                 QString *error)
{
    mins.clear();
    maxs.clear();

    // Причина отказа видна в подсказке волны (серая заглушка),
    // а не только в отладчике: иначе не понять, почему не синяя
    auto fail=[&](const QString &reason) -> bool
    {
        if(error!=nullptr)
            *error=reason;
        qDebug() << "WaveStrip peaks failed:" << filePath << reason;
        return false;
    };

    if(buckets<=0)
        return fail(QStringLiteral("bad buckets"));

    OpusFileReader reader;

    if(!reader.open(filePath, 8000))
        return fail(QStringLiteral("open failed: ")+reader.errorString());

    const qint64 totalMs=reader.durationMs();

    if(totalMs<=0)
        return fail(QStringLiteral("no duration"));

    if(totalMs>PEAK_MAX_MS)
        return fail(QStringLiteral("too long"));

    const int channels=qMax(1, reader.channels());
    const qint64 totalFrames=totalMs*8000/1000;

    if(totalFrames<=0)
        return fail(QStringLiteral("no frames"));

    mins.fill(1.0f, buckets);
    maxs.fill(-1.0f, buckets);

    const int CHUNK_FRAMES=4800;
    QVector<short> buf(CHUNK_FRAMES*channels);
    qint64 frameBase=0;

    // Ноль — не всегда конец: preskip в единицах 48 кГц на 8 кГц
    // съедает первые пакеты целиком (fix/539 чинил только стерео).
    // Терпим подряд идущие нули, рвем по лимиту
    int zeroStreak=0;

    while(frameBase<totalFrames && zeroStreak<64)
    {
        const int got=reader.readPcm(buf.data(), CHUNK_FRAMES);

        if(got<=0)
        {
            zeroStreak++;
            continue;
        }

        zeroStreak=0;

        for(int k=0; k<got*channels; ++k)
        {
            const qint64 frame=frameBase+k/channels;
            int b=static_cast<int>(frame*buckets/totalFrames);

            if(b<0)
                b=0;
            else if(b>=buckets)
                b=buckets-1;

            const float v=static_cast<float>(buf[k])/32768.0f;

            if(v<mins[b])
                mins[b]=v;
            if(v>maxs[b])
                maxs[b]=v;
        }

        frameBase+=got;
    }

    // Нетронутые корзины (хвост короче файла): тишина, а не ±1
    for(int b=0; b<buckets; ++b)
    {
        if(maxs[b]<mins[b])
        {
            mins[b]=0.0f;
            maxs[b]=0.0f;
        }
    }

    if(frameBase<=0)
        return fail(QStringLiteral("no audio data"));

    // Автогейн под голос: запись с микрофона часто тихая (пик 0.1-0.2),
    // линейная волна тогда ниткой. Тянем пик к 0.9, но не больше 6x,
    // чтобы шум в паузах не раздувало. Один громкий клик при этом
    // прижмет остальное — приемлемо для коротких заметок
    float gmax=0.0f;

    for(int b=0; b<buckets; ++b)
    {
        gmax=qMax(gmax, qAbs(mins[b]));
        gmax=qMax(gmax, qAbs(maxs[b]));
    }

    if(gmax>0.02f && gmax<0.9f)
    {
        const float gain=qMin(0.9f/gmax, 6.0f);

        for(int b=0; b<buckets; ++b)
        {
            mins[b]=qBound(-1.0f, mins[b]*gain, 1.0f);
            maxs[b]=qBound(-1.0f, maxs[b]*gain, 1.0f);
        }
    }

    return true;
}


// Окно просмотра [startMs, endMs): зум под отрезок и ручные +/−
void WaveStrip::setViewWindow(qint64 startMs, qint64 endMs)
{
    if(totalMs<=0 || endMs<=startMs)
        return;

    viewFull=false;
    viewStartMs=qBound(0LL, startMs, totalMs);
    viewEndMs=qBound(0LL, endMs, totalMs);

    if(viewEndMs<=viewStartMs)
        viewFull=true;

    update();
}


// Все назад: весь файл в полосе
void WaveStrip::resetView(void)
{
    viewFull=true;
    viewStartMs=0;
    viewEndMs=0;
    update();
}


// Приблизить вдвое вокруг позиции (или центра окна)
void WaveStrip::zoomIn(void)
{
    if(totalMs<=0)
        return;

    qint64 w0=viewFull ? 0 : viewStartMs;
    qint64 w1=viewFull ? totalMs : viewEndMs;
    const qint64 center=(posMs>=w0 && posMs<=w1) ? posMs : (w0+w1)/2;
    qint64 half=qMax(1000LL, (w1-w0)/4);

    viewFull=false;
    viewStartMs=qBound(0LL, center-half, totalMs);
    viewEndMs=qBound(0LL, center+half, totalMs);

    if(viewEndMs-viewStartMs>=totalMs)
        resetView();
    else
        update();
}


// Отдалить вдвое (до всего файла)
void WaveStrip::zoomOut(void)
{
    if(totalMs<=0 || viewFull)
        return;

    const qint64 center=(viewStartMs+viewEndMs)/2;
    const qint64 half=(viewEndMs-viewStartMs);

    viewStartMs=qBound(0LL, center-half, totalMs);
    viewEndMs=qBound(0LL, center+half, totalMs);

    if(viewEndMs-viewStartMs>=totalMs)
        resetView();
    else
        update();
}


// Окно просмотра сдвигается чтобы точка была видна
void WaveStrip::centerOn(qint64 posMs)
{
    if(totalMs<=0 || viewFull)
        return;

    const qint64 w=(viewEndMs-viewStartMs)/2;

    viewStartMs=qBound(0LL, posMs-w, totalMs);
    viewEndMs=qBound(0LL, posMs+w, totalMs);

    if(viewEndMs-viewStartMs>=totalMs)
        resetView();
    else
        update();
}


// Весь ли файл в полосе (для авто-зума диалога)
bool WaveStrip::isFullView(void) const
{
    return viewFull;
}


// Подпись точки B ("остановка" — задает диалог со своим tr)
void WaveStrip::setStopWord(const QString &word)
{
    stopWord=word;
    update();
}


// Доля позиции в окне просмотра
qreal WaveStrip::frac(qint64 pos) const
{
    qint64 w0=viewFull ? 0 : viewStartMs;
    qint64 w1=viewFull ? totalMs : viewEndMs;

    if(totalMs<=0 || w1<=w0)
        return 0.0;

    return qBound(0.0, static_cast<qreal>(pos-w0)/static_cast<qreal>(w1-w0), 1.0);
}


// Позиция по x-координате (в окне просмотра)
qint64 WaveStrip::posAt(int x) const
{
    const int pad=4;
    const int usable=width()-pad*2;

    qint64 w0=viewFull ? 0 : viewStartMs;
    qint64 w1=viewFull ? totalMs : viewEndMs;

    if(usable<=0 || totalMs<=0 || w1<=w0)
        return 0;

    const qreal f=qBound(0.0, static_cast<qreal>(x-pad)/static_cast<qreal>(usable), 1.0);

    return w0+static_cast<qint64>(f*static_cast<qreal>(w1-w0));
}


// Высота серой псевдо-корзины i: хеш абсолютной 40-мс корзины
// с фиксированным зерном (у заглушки одна картинка на всех)
qreal WaveStrip::barHeight(int i, int count) const
{
    qint64 w0=viewFull ? 0 : viewStartMs;
    qint64 w1=viewFull ? totalMs : viewEndMs;

    const qint64 bucket=(count>0 && w1>w0)
        ? (w0+i*(w1-w0)/count)/40
        : i;

    uint x=static_cast<uint>(bucket)*2654435761u;
    x^=x>>15;
    x*=1103515245u;
    x^=x>>13;

    return 0.25+0.75*static_cast<qreal>(x%1000)/1000.0;
}


void WaveStrip::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const int pad=4;
    const int labelTop=14;
    const int barsTop=18;
    const int baseY=height()-10;

    // Подложка отрезка между A и B (приглушенный синий Audacity)
    if(segHas && totalMs>0 && segEndMs>segStartMs)
    {
        const int x1=pad+static_cast<int>(frac(segStartMs)*(width()-pad*2));
        const int x2=pad+static_cast<int>(frac(segEndMs)*(width()-pad*2));

        painter.fillRect(x1, barsTop-2, x2-x1, baseY-barsTop+2,
                         QColor(0, 0, 153, 28));
    }

    // Палитра в духе Audacity: светлый фон, тёмно-синяя волна
    painter.fillRect(0, barsTop-2, width(), baseY-barsTop+4,
                     QColor(232, 232, 238));

    // Волна: тонкие (1px) вертикальные линии на каждый пиксель.
    // Без сглаживания: иначе линии в кашу.
    // Синяя — настоящие пики .opus, серая — заглушка для остальных:
    // цвет честно говорит, настоящее это или нет
    const int count=width()-pad*2;
    const int midY=barsTop+(baseY-barsTop)/2;
    const int amp=(baseY-barsTop)/2;

    painter.setRenderHint(QPainter::Antialiasing, false);

    const bool realWave=hasPeaks() && totalMs>0;
    const QColor waveColor=realWave ? QColor(0, 0, 153)
                                    : QColor(150, 150, 160);

    // Нулевая ось тем же цветом, но прозрачнее
    painter.setPen(QColor(waveColor.red(), waveColor.green(),
                         waveColor.blue(), 90));
    painter.drawLine(pad, midY, width()-pad, midY);
    painter.setPen(waveColor);

    // Настоящая волна (.opus): min/max корзин на каждый пиксель
    if(realWave)
    {
        const int n=peakMaxs.size();
        const qint64 w0=viewFull ? 0 : viewStartMs;
        const qint64 w1=viewFull ? totalMs : viewEndMs;

        if(n>0 && w1>w0 && count>0)
        {
            for(int i=0; i<count; ++i)
            {
                // Окно пикселя в корзинах пиков: min/max по диапазону,
                // вырожденный диапазон — одна корзина
                const double m0=static_cast<double>(w0)+
                    static_cast<double>(w1-w0)*i/count;
                const double m1=static_cast<double>(w0)+
                    static_cast<double>(w1-w0)*(i+1)/count;

                int b0=qBound(0, static_cast<int>(m0/totalMs*n), n-1);
                int b1=qBound(0, static_cast<int>(ceil(m1/totalMs*n))-1, n-1);

                if(b1<b0)
                    b1=b0;

                float mn=1.0f;
                float mx=-1.0f;
                for(int b=b0; b<=b1; ++b)
                {
                    if(peakMins[b]<mn)
                        mn=peakMins[b];
                    if(peakMaxs[b]>mx)
                        mx=peakMaxs[b];
                }

                if(mx<mn)
                {
                    mn=0.0f;
                    mx=0.0f;
                }

                const int x=pad+i;
                const int yTop=midY-static_cast<int>(qBound(0.0f, mx, 1.0f)*amp);
                const int yBot=midY+static_cast<int>(qBound(0.0f, -mn, 1.0f)*amp);

                painter.drawLine(x, yTop, x, qMax(yBot, yTop+1));
            }
        }
    }
    else
    {
        // Серая заглушка для не-opus: те же тонкие линии,
        // высота — стабильный хеш 40-мс корзины
        for(int i=0; i<count; ++i)
        {
            const int x=pad+i;
            const int h=qMax(1, static_cast<int>(barHeight(i, count)*amp));

            painter.drawLine(x, midY-h, x, midY+h);
        }
    }
    painter.setRenderHint(QPainter::Antialiasing, true);

    // Прогресс: серая канавка + синяя заливка до позиции
    painter.fillRect(pad, baseY-2, width()-pad*2, 4, QColor(0, 0, 0, 30));
    painter.fillRect(pad, baseY-2,
                     static_cast<int>(frac(posMs)*(width()-pad*2)), 4,
                     QColor(0, 0, 153));

    // Головка: темная риска + точка на линии прогресса.
    // Позиция вне окна (зум) — треугольник с края, а не палка
    const qint64 w0=viewFull ? 0 : viewStartMs;
    const qint64 w1=viewFull ? totalMs : viewEndMs;
    const int px=pad+static_cast<int>(frac(posMs)*(width()-pad*2));

    if(totalMs>0 && posMs>=w0 && posMs<=w1)
    {
        painter.setPen(QColor(51, 51, 51));
        painter.drawLine(px, barsTop-2, px, baseY+2);
        painter.setBrush(QColor(51, 51, 51));
        painter.drawEllipse(px-4, baseY-6, 8, 8);
    }
    else if(totalMs>0)
    {
        // Вне окна: маркер-указатель с того края, где звук
        const bool left=posMs<w0;
        const int ex=left ? pad : width()-pad;

        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(51, 51, 51));

        QPolygon arrow;
        arrow << QPoint(ex+(left ? -6 : 6), baseY-8)
              << QPoint(ex+(left ? -6 : 6), baseY+2)
              << QPoint(ex, baseY-3);
        painter.drawPolygon(arrow);
    }

    // Границы отрезка: пунктир + подписи со значениями
    if(segHas && totalMs>0 && segEndMs>segStartMs)
    {
        const int x1=pad+static_cast<int>(frac(segStartMs)*(width()-pad*2));
        const int x2=pad+static_cast<int>(frac(segEndMs)*(width()-pad*2));

        QPen dashPen(QColor(0, 0, 153), 1.5, Qt::DashLine);
        painter.setPen(dashPen);
        painter.drawLine(x1, barsTop-2, x1, baseY+2);
        painter.drawLine(x2, barsTop-2, x2, baseY+2);

        painter.setPen(QColor(0, 0, 153));
        painter.drawText(x1+3, labelTop,
                         QStringLiteral("A ")+
                         VoiceNoteHelper::formatDuration(segStartMs));

        const QString bText=QStringLiteral("B ")+
                            VoiceNoteHelper::formatDuration(segEndMs)+
                            (stopWord.isEmpty() ? QString() :
                             QStringLiteral(" • ")+stopWord);
        const int bWidth=painter.fontMetrics().width(bText);
        const int aWidth=painter.fontMetrics().width(
            QStringLiteral("A ")+VoiceNoteHelper::formatDuration(segStartMs));

        // Подписи наехали друг на друга (длинный файл целиком
        // в полосе) — B уходит второй строкой, иначе не прочесть
        if(x2-3-bWidth < x1+3+aWidth)
            painter.drawText(qMax(pad, x2-3-bWidth), labelTop+13, bText);
        else
            painter.drawText(qMax(pad, x2-3-bWidth), labelTop, bText);
    }
}


void WaveStrip::mousePressEvent(QMouseEvent *event)
{
    if(event->button()==Qt::LeftButton)
        emit seekRequested(posAt(event->x()));
}


void WaveStrip::mouseMoveEvent(QMouseEvent *event)
{
    if(event->buttons() & Qt::LeftButton)
        emit seekRequested(posAt(event->x()));
}


// Единый диалог аудио-тега (вариант A): файл + плеер + волна +
// нарезка + вставка. Точность — миллисекунды (как у плееров),
// на практике упирается в кодек (opus почти сэмпл-точный,
// mp3 — десятки миллисекунд)
AudioTagDialog::AudioTagDialog(const QString &workDir,
                               const QString &presetHref,
                               qint64 presetStartMs,
                               qint64 presetEndMs,
                               QWidget *parent) : QDialog(parent),
    workDir(workDir),
    totalMs(0),
    segTouched(false),
    endTouched(false),
    lastTouchedStart(true),
    allowInsert(true),
    allowFileInsert(true),
    player(nullptr),
    opusPlayer(nullptr),
    useOpusPlayer(false)
{
    setWindowTitle(tr("Voice note / audio / video"));
    setModal(true);

    fileCombo=new QComboBox(this);
    playButton=new QPushButton(QStringLiteral("▶ ")+tr("Listen"), this);
    playButton->setCheckable(true);
    playButton->setMinimumWidth(96);
    timeLabel=new QLabel(QStringLiteral("0:00 / 0:00"), this);
    loopCheck=new QCheckBox(QStringLiteral("↻ ")+tr("loop segment"), this);
    wave=new WaveStrip(this);
    markStartButton=new QPushButton(QStringLiteral("A"), this);
    markStartButton->setToolTip(tr("Segment start from current position"));
    markStartButton->setMinimumWidth(52);
    markEndButton=new QPushButton(QStringLiteral("B"), this);
    markEndButton->setToolTip(tr("Segment end at current position"));
    markEndButton->setMinimumWidth(52);
    nudgeBackButton=new QPushButton(QStringLiteral("-1s"), this);
    nudgeBackButton->setToolTip(tr("Move last touched bound 1s back"));
    nudgeFwdButton=new QPushButton(QStringLiteral("+1s"), this);
    nudgeFwdButton->setToolTip(tr("Move last touched bound 1s forward"));
    zoomInButton=new QPushButton(QStringLiteral("+"), this);
    zoomInButton->setToolTip(tr("Zoom in"));
    zoomOutButton=new QPushButton(QStringLiteral("−"), this);
    zoomOutButton->setToolTip(tr("Zoom out"));
    zoomAllButton=new QPushButton(tr("All"), this);
    zoomAllButton->setToolTip(tr("Show whole file"));
    srcHintLabel=new QLabel(this);
    startEdit=new QTimeEdit(this);
    endEdit=new QTimeEdit(this);
    startEdit->setDisplayFormat(QStringLiteral("m:ss.zzz"));
    endEdit->setDisplayFormat(QStringLiteral("m:ss.zzz"));
    fromStartButton=new QPushButton(tr("from cursor"), this);
    fromStartButton->setToolTip(tr("Take start from current position"));
    fromEndButton=new QPushButton(tr("from cursor"), this);
    fromEndButton->setToolTip(tr("Take end from current position"));
    segLenLabel=new QLabel(this);
    wholeCheck=new QCheckBox(tr("Whole file"), this);
    statusLabel=new QLabel(this);
    transcribeButton=new QPushButton(tr("Transcribe..."), this);
    transcribeButton->setToolTip(tr("Speech to text, engine is chosen at start"));
    toPlaylistButton=new QPushButton(QStringLiteral("♫ ")+tr("To playlist..."), this);
    cancelButton=new QPushButton(tr("Cancel"), this);
    insertFileButton=new QPushButton(tr("Insert file"), this);
    insertSegmentButton=new QPushButton(tr("Insert segment"), this);
    insertSegmentButton->setDefault(true);

    wave->setStopWord(tr("stop"));

    // Файлы каталога записи голосовыми ссылками (синкаемые,
    // относительные). file:// для ручного переноса: если предвыбран
    // внешний файл, он добавляется отдельным пунктом
    fileCombo->blockSignals(true);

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

    fileCombo->blockSignals(false);

    if(presetStartMs>=0)
        startEdit->setTime(QTime(0, 0).addMSecs(static_cast<int>(presetStartMs)));

    if(presetEndMs>presetStartMs)
    {
        endEdit->setTime(QTime(0, 0).addMSecs(static_cast<int>(presetEndMs)));
        endTouched=true;
        segTouched=true;
    }

    wholeCheck->setChecked(!segTouched);

    QHBoxLayout *fileLayout=new QHBoxLayout();
    fileLayout->addWidget(new QLabel(tr("File:"), this));
    fileLayout->addWidget(fileCombo, 1);

    QHBoxLayout *playerLayout=new QHBoxLayout();
    playerLayout->addWidget(playButton);
    playerLayout->addWidget(timeLabel);
    playerLayout->addWidget(loopCheck);
    playerLayout->addStretch(1);

    QHBoxLayout *cutLayout=new QHBoxLayout();
    cutLayout->addWidget(markStartButton);
    cutLayout->addWidget(markEndButton);
    cutLayout->addWidget(nudgeBackButton);
    cutLayout->addWidget(nudgeFwdButton);
    cutLayout->addStretch(1);
    cutLayout->addWidget(zoomInButton);
    cutLayout->addWidget(zoomOutButton);
    cutLayout->addWidget(zoomAllButton);
    cutLayout->addWidget(srcHintLabel);

    // Пунктирный бокс отрезка с макета: поля + длина + whole + hint.
    // Один layout на фрейме: сетка полей и нижние ряды вложены
    // в общий вертикальный (второй setLayout на виджет Qt молча
    // режет с warning, виджеты pile up в (0,0) и едут друг на друга)
    QFrame *segBox=new QFrame(this);
    segBox->setObjectName(QStringLiteral("segBox"));
    segBox->setStyleSheet(QStringLiteral("QFrame#segBox { border: 1px dashed #2d7dc2; "
                                          "border-radius: 6px; background: #e9f4ff; }"));

    QVBoxLayout *segBoxLayout=new QVBoxLayout(segBox);

    QGridLayout *segGrid=new QGridLayout();
    segGrid->addWidget(new QLabel(tr("Start:"), segBox), 0, 0);
    segGrid->addWidget(startEdit, 0, 1);
    segGrid->addWidget(fromStartButton, 0, 2);
    segGrid->addWidget(new QLabel(tr("End:"), segBox), 1, 0);
    segGrid->addWidget(endEdit, 1, 1);
    segGrid->addWidget(fromEndButton, 1, 2);

    QHBoxLayout *segSumLayout=new QHBoxLayout();
    segSumLayout->addStretch(1);
    segSumLayout->addWidget(segLenLabel);
    segSumLayout->addWidget(wholeCheck);
    segSumLayout->addStretch(1);

    segBoxLayout->addLayout(segGrid);
    segBoxLayout->addLayout(segSumLayout);

    QLabel *hintLabel=new QLabel(tr("A/B and ±1s move last touched field, "
                                    "repeat after end returns to A"), segBox);
    hintLabel->setWordWrap(true);
    segBoxLayout->addWidget(hintLabel);

    QHBoxLayout *footerLayout=new QHBoxLayout();
    footerLayout->addWidget(toPlaylistButton);
    footerLayout->addWidget(transcribeButton);
    footerLayout->addStretch(1);
    footerLayout->addWidget(cancelButton);
    footerLayout->addWidget(insertFileButton);
    footerLayout->addWidget(insertSegmentButton);

    QVBoxLayout *centralLayout=new QVBoxLayout(this);
    centralLayout->addLayout(fileLayout);
    centralLayout->addLayout(playerLayout);
    centralLayout->addWidget(wave);
    centralLayout->addLayout(cutLayout);
    centralLayout->addWidget(segBox);
    centralLayout->addWidget(statusLabel);
    centralLayout->addLayout(footerLayout);
    setLayout(centralLayout);

    // Ctrl+Enter — вставить отрезок (как OK по умолчанию)
    QShortcut *acceptShortcut=new QShortcut(QKeySequence(QStringLiteral("Ctrl+Return")), this);
    connect(acceptShortcut, &QShortcut::activated,
            this,          &AudioTagDialog::onInsertSegment);

    QShortcut *acceptNumpad=new QShortcut(QKeySequence(QStringLiteral("Ctrl+Enter")), this);
    connect(acceptNumpad, &QShortcut::activated,
            this,         &AudioTagDialog::onInsertSegment);

    connect(fileCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this,      &AudioTagDialog::onFileChanged);
    connect(playButton, &QPushButton::toggled,
            this,       &AudioTagDialog::onPlayToggled);
    connect(wave, &WaveStrip::seekRequested,
            this, &AudioTagDialog::onSliderSeek);
    connect(markStartButton, &QPushButton::clicked,
            this,            &AudioTagDialog::onMarkStart);
    connect(markEndButton, &QPushButton::clicked,
            this,          &AudioTagDialog::onMarkEnd);
    connect(fromStartButton, &QPushButton::clicked,
            this,            &AudioTagDialog::onFromStart);
    connect(fromEndButton, &QPushButton::clicked,
            this,          &AudioTagDialog::onFromEnd);
    connect(nudgeBackButton, &QPushButton::clicked,
            this,            &AudioTagDialog::onNudgeBack);
    connect(nudgeFwdButton, &QPushButton::clicked,
            this,            &AudioTagDialog::onNudgeFwd);
    connect(zoomInButton, &QPushButton::clicked,
            this,         &AudioTagDialog::onZoomIn);
    connect(zoomOutButton, &QPushButton::clicked,
            this,          &AudioTagDialog::onZoomOut);
    connect(zoomAllButton, &QPushButton::clicked,
            this,          &AudioTagDialog::onZoomAll);
    connect(startEdit, &QTimeEdit::timeChanged,
            this,      &AudioTagDialog::onRangeEdited);
    connect(endEdit, &QTimeEdit::timeChanged,
            this,    &AudioTagDialog::onRangeEdited);
    connect(wholeCheck, &QCheckBox::toggled,
            this,       &AudioTagDialog::onWholeFileToggled);
    connect(toPlaylistButton, &QPushButton::clicked,
            this,             &AudioTagDialog::onAddToPlaylist);
    connect(transcribeButton, &QPushButton::clicked,
            this,             &AudioTagDialog::onTranscribe);
    connect(cancelButton, &QPushButton::clicked,
            this,         &AudioTagDialog::reject);
    connect(insertFileButton, &QPushButton::clicked,
            this,             &AudioTagDialog::onInsertFile);
    connect(insertSegmentButton, &QPushButton::clicked,
            this,                &AudioTagDialog::onInsertSegment);

    loadCurrentFile();
    refreshSegment();
}


AudioTagDialog::~AudioTagDialog(void)
{
    // Прогон убивается раньше плеера: иначе finished-процесс
    // прилетит в полуразобранный диалог
    if(transcriptRunner!=nullptr)
    {
        transcriptRunner->cancel();
        delete transcriptRunner;
        transcriptRunner=nullptr;
    }
    if(transcriptTiny!=nullptr)
    {
        transcriptTiny->cancel();
        delete transcriptTiny;
        transcriptTiny=nullptr;
    }

    stopPlayback();
}


// Режим только прослушивания: кнопки вставки и "Весь файл"
// прячутся, вместо Отмены — Закрыть
void AudioTagDialog::setAllowInsert(bool allow)
{
    allowInsert=allow;

    insertFileButton->setVisible(allow);
    insertSegmentButton->setVisible(allow);
    wholeCheck->setVisible(allow);

    if(!allow)
        cancelButton->setText(tr("Close"));

    updateButtons();
}


// Вставка целого файла имеет смысл только для voicenote://
void AudioTagDialog::setAllowFileInsert(bool allow)
{
    allowFileInsert=allow;
    updateButtons();
}


// Итоговый href отрезка (с #t=... и &h=hex оригинала),
// пусто если диалог не принят. Хэш считается от текущего
// файла: замена/перекодировка потом поймается проверкой
QString AudioTagDialog::rangeHref(void) const
{
    return VoiceNoteHelper::makeRangeHref(baseHref(), startMs(), endMs(),
                                          VoiceNoteHelper::fileHashShort16(filePath));
}


// Href целого текущего файла с голым хэшем (#h=...)
QString AudioTagDialog::hashHref(void) const
{
    return VoiceNoteHelper::makeHashHref(baseHref(),
                                         VoiceNoteHelper::fileHashShort16(filePath));
}


// Расшифрованный href (как выбран в combo на момент прогона),
// пусто если транскрипции не было
QString AudioTagDialog::transcribedHref(void) const
{
    return transcribedHrefValue;
}


// Сегменты расшифровки (со временем), пусто если
// диалог принят не через транскрипцию
QList<VoiceTranscriptSegment> AudioTagDialog::transcriptSegments(void) const
{
    return transcriptSegmentsValue;
}


// Старт/отмена транскрипции текущего файла. Плеер останавливается:
// два потребителя аудио (плеер + чанкер) на одном файле не нужны,
// нарезка идет по файлу, а не по эфиру
void AudioTagDialog::onTranscribe(void)
{
    if((transcriptRunner!=nullptr && transcriptRunner->isRunning()) ||
       (transcriptTiny!=nullptr && transcriptTiny->isRunning()))
    {
        if(transcriptRunner!=nullptr)
            transcriptRunner->cancel();
        if(transcriptTiny!=nullptr)
            transcriptTiny->cancel();
        transcribeButton->setText(tr("Transcribe..."));
        statusLabel->setText(tr("Transcription cancelled"));
        return;
    }

    const QString audioPath=VoiceNoteHelper::resolveFilePath(workDir, baseHref());

    // Внешний file:// мог исчезнуть между открытием диалога и кликом
    if(audioPath.isEmpty() || !QFileInfo::exists(audioPath))
    {
        statusLabel->setText(tr("Audio file not found, cannot transcribe"));
        return;
    }

    // Движок выбирается здесь же (feat/311): память отдельная
    // от микрофона, отмена — тихий выход
    const QString engine=TranscribeEngineDialog::askEngine(this);

    if(engine.isEmpty())
        return;

    if(engine==QStringLiteral("accurate") && transcriptRunner==nullptr)
    {
        transcriptRunner=new VoiceTranscriptRunner(this);
        connect(transcriptRunner, &VoiceTranscriptRunner::progress,
                this, &AudioTagDialog::onTranscriptProgress);
        connect(transcriptRunner, &VoiceTranscriptRunner::finished,
                this, &AudioTagDialog::onTranscriptFinished);
        connect(transcriptRunner, &VoiceTranscriptRunner::failed,
                this, &AudioTagDialog::onTranscriptFailed);
    }

    if(engine!=QStringLiteral("accurate") && transcriptTiny==nullptr)
    {
        transcriptTiny=new TinyTranscriptRunner(this);
        connect(transcriptTiny, &TinyTranscriptRunner::progress,
                this, &AudioTagDialog::onTranscriptProgress);
        connect(transcriptTiny, &TinyTranscriptRunner::finished,
                this, &AudioTagDialog::onTranscriptFinished);
        connect(transcriptTiny, &TinyTranscriptRunner::failed,
                this, &AudioTagDialog::onTranscriptFailed);
    }

    stopPlayback();
    transcribedHrefValue.clear();
    transcriptSegmentsValue.clear();
    transcribeButton->setText(tr("Cancel transcription"));

    if(engine==QStringLiteral("accurate"))
        transcriptRunner->start(audioPath);
    else
        transcriptTiny->start(audioPath);
}


// Прогресс по кускам вида "2/6": та же строка, что в пробе
void AudioTagDialog::onTranscriptProgress(int done, int total)
{
    if(total>0)
        statusLabel->setText(tr("Transcribing %1/%2...").arg(done).arg(total));
    else
        statusLabel->setText(tr("Splitting audio..."));
}


// Готово: диалог принимается кодом транскрипции, вставку
// (блок или вложение+заглушка) делает вызывающая сторона
void AudioTagDialog::onTranscriptFinished(const QList<VoiceTranscriptSegment> &segments)
{
    transcribeButton->setText(tr("Transcribe..."));

    if(segments.isEmpty())
    {
        statusLabel->setText(tr("Transcription is empty (silence?)"));
        return;
    }

    transcribedHrefValue=baseHref();
    transcriptSegmentsValue=segments;
    statusLabel->setText(tr("Transcribed: %1 characters").arg(
        VoiceTranscript::fullText(segments).length()));
    done(ResultTranscript);
}


// Отказ сайдкара: диалог остается открыт, файл и плеер целы
void AudioTagDialog::onTranscriptFailed(const QString &message)
{
    transcribeButton->setText(tr("Transcribe..."));
    statusLabel->setText(message);
}


// Базовый href без диапазона (как выбран в combo)
QString AudioTagDialog::baseHref(void) const
{
    return fileCombo->currentData().toString();
}


qint64 AudioTagDialog::startMs(void) const
{
    return static_cast<qint64>(startEdit->time().msecsSinceStartOfDay());
}


qint64 AudioTagDialog::endMs(void) const
{
    return static_cast<qint64>(endEdit->time().msecsSinceStartOfDay());
}


// Пробленная длительность файла, -1 если еще неизвестна
qint64 AudioTagDialog::fileDurationMs(void) const
{
    return totalMs>0 ? totalMs : -1;
}


// Чистая проверка: отрезок валиден и целиком внутри
// известной длительности
bool AudioTagDialog::isValidSegment(qint64 start, qint64 end,
                                    qint64 total)
{
    if(total<=0)
        return false;

    return start>=0 && end>start && end<=total;
}


// Состояние кнопок (для тестов smoke)
bool AudioTagDialog::isSegmentInsertEnabled(void) const
{
    return insertSegmentButton->isEnabled();
}


// Состояние кнопок (для тестов smoke)
bool AudioTagDialog::isFileInsertEnabled(void) const
{
    return insertFileButton->isEnabled();
}


// Текущая позиция плеера (оба бэкенда)
qint64 AudioTagDialog::currentPositionMs(void) const
{
    if(useOpusPlayer && opusPlayer!=nullptr)
        return opusPlayer->positionMs();

    if(player!=nullptr)
        return player->position();

    return 0;
}


// Остановить оба бэкенда перед сменой файла/закрытием
void AudioTagDialog::stopPlayback(void)
{
    if(playButton->isChecked())
    {
        playButton->blockSignals(true);
        playButton->setChecked(false);
        playButton->blockSignals(false);
        playButton->setText(QStringLiteral("▶ ")+tr("Listen"));
    }

    if(useOpusPlayer && opusPlayer!=nullptr)
        opusPlayer->pause();
    else if(player!=nullptr)
        player->pause();
}


// Загрузить медиа для текущего файла combo (движок+волна)
void AudioTagDialog::loadCurrentFile(void)
{
    stopPlayback();

    totalMs=0;
    filePath=VoiceNoteHelper::resolveFilePath(workDir, baseHref());

    // Движок собирается под расширение: .opus играет собственный
    // декодер (бэкенд Qt его вне Linux не умеет), остальное —
    // QMediaPlayer как раньше
    if(player!=nullptr)
    {
        delete player;
        player=nullptr;
    }

    if(opusPlayer!=nullptr)
    {
        delete opusPlayer;
        opusPlayer=nullptr;
    }

    useOpusPlayer=filePath.endsWith(QStringLiteral(".opus"), Qt::CaseInsensitive);

    if(useOpusPlayer)
    {
        opusPlayer=new OpusPlayer(this);

        connect(opusPlayer, &OpusPlayer::positionChanged,
                this,       &AudioTagDialog::onPositionChanged);
        connect(opusPlayer, &OpusPlayer::durationChanged,
                this,       &AudioTagDialog::onDurationChanged);
        connect(opusPlayer, &OpusPlayer::finished,
                this,       &AudioTagDialog::onOpusFinished);

        // Диагностика пути: абсолютный, размер, читаемость
        const QString absolutePath=QFileInfo(filePath).absoluteFilePath();
        const QFileInfo checkFile(absolutePath);
        qDebug() << "AudioTag file" << absolutePath
                 << "exists" << checkFile.isFile()
                 << "size" << checkFile.size()
                 << "readable" << checkFile.isReadable();

        if(!checkFile.isFile() || !opusPlayer->setFile(absolutePath))
        {
            timeLabel->setText(tr("File not found"));
            playButton->setEnabled(false);
        }
    }
    else
    {
        player=new QMediaPlayer(this);

        connect(player, &QMediaPlayer::positionChanged,
                this,   &AudioTagDialog::onPositionChanged);
        connect(player, &QMediaPlayer::durationChanged,
                this,   &AudioTagDialog::onDurationChanged);
        connect(player, QOverload<QMediaPlayer::State>::of(&QMediaPlayer::stateChanged),
                this,   &AudioTagDialog::onStateChanged);
        connect(player, &QMediaPlayer::mediaStatusChanged,
                this,   &AudioTagDialog::onMediaStatusChanged);
        connect(player, QOverload<QMediaPlayer::Error>::of(&QMediaPlayer::error),
                this,   &AudioTagDialog::onPlayerError);

        const QString absolutePath=QFileInfo(filePath).absoluteFilePath();
        const QFileInfo checkFile(absolutePath);
        qDebug() << "AudioTag file" << absolutePath
                 << "exists" << checkFile.isFile()
                 << "size" << checkFile.size()
                 << "readable" << checkFile.isReadable();

        if(!checkFile.isFile())
        {
            timeLabel->setText(tr("File not found"));
            playButton->setEnabled(false);
        }
        else
            player->setMedia(QUrl::fromLocalFile(absolutePath));
    }

    // Волна: настоящие пики для .opus, остальным — серая заглушка.
    // Причина заглушки видна в подсказке полосы (иначе не понять,
    // почему вместо синей волны серая). Окно — весь файл
    if(useOpusPlayer)
    {
        QVector<float> mins, maxs;
        QString peakError;

        if(WaveStrip::computeOpusPeaks(QFileInfo(filePath).absoluteFilePath(),
                                       WaveStrip::PEAK_BUCKETS, mins, maxs, &peakError))
        {
            wave->setPeaks(mins, maxs);
            wave->setToolTip(tr("Real waveform (.opus)"));
        }
        else
        {
            wave->clearPeaks();
            wave->setToolTip(tr("Placeholder wave: %1").arg(peakError));
        }
    }
    else
    {
        wave->clearPeaks();
        wave->setToolTip(tr("Placeholder wave: not an Opus file"));
    }
    wave->resetView();
    // totalMs уже прилетел синхронно из OpusPlayer::setFile
    // (durationChanged внутри loadCurrentFile). Обнулять его
    // нельзя: иначе hasPeaks есть, а total=0 — и синяя волна
    // рисуется серой при честном тултипе "настоящая"
    wave->setTotal(totalMs);
    wave->setPosition(0);
    wave->setSegment(false, 0, 0);

    // Подсказка источника: схема и расширение
    const QString scheme=baseHref().section(QStringLiteral("://"), 0, 0);
    const QString ext=QFileInfo(filePath).suffix().toLower();
    srcHintLabel->setText(QStringLiteral("♪ ")+scheme+
                          (ext.isEmpty() ? QString() : QStringLiteral(", ")+ext));

    updateButtons();
}


// Пересчитать заголовок, волну, длину отрезка, кнопки
void AudioTagDialog::refreshSegment(void)
{
    const qint64 start=startMs();
    const qint64 end=endMs();
    const bool valid=segTouched && start<end;

    if(totalMs>0 && valid)
        wave->setSegment(true, start, end);
    else
        wave->setSegment(false, 0, 0);

    if(valid && end>start)
        segLenLabel->setText(tr("Segment length: %1").arg(
            VoiceNoteHelper::formatDuration(end-start)));
    else
        segLenLabel->setText(tr("Segment length: —"));

    if(valid)
        setWindowTitle(tr("Voice note / audio / video")+
                       QStringLiteral(" ")+
                       VoiceNoteHelper::linkTextRange(start, end));
    else
        setWindowTitle(tr("Voice note / audio / video"));

    // Авто-масштаб: отрезок задан, смотрим целиком — волна сама
    // зумится на отрезок с полями (для лекций, где весь файл
    // в полосе дает секунды на пиксель). Ручное "Всё" держится
    // до следующей правки границ
    if(valid && totalMs>0 && !wholeCheck->isChecked() && wave->isFullView())
    {
        const qint64 pad=qBound(2000LL, (end-start)/2, 30000LL);
        wave->setViewWindow(start-pad, end+pad);
    }

    updateButtons();
}


// Доступность кнопок из текущего состояния
void AudioTagDialog::updateButtons(void)
{
    const bool fileOk=!filePath.isEmpty() && QFileInfo(filePath).isFile();
    const bool whole=wholeCheck->isChecked();
    const bool segValid=segTouched && isValidSegment(startMs(), endMs(), totalMs);
    const bool voiceBase=baseHref().startsWith(QStringLiteral("voicenote://"));

    if(playButton!=nullptr && fileOk)
        playButton->setEnabled(true);

    // Ручки отрезка живут только в режиме отрезка
    markStartButton->setEnabled(!whole && totalMs>0);
    markEndButton->setEnabled(!whole && totalMs>0);
    nudgeBackButton->setEnabled(!whole && segValid);
    nudgeFwdButton->setEnabled(!whole && segValid);
    startEdit->setEnabled(!whole);
    endEdit->setEnabled(!whole);
    fromStartButton->setEnabled(!whole && totalMs>0);
    fromEndButton->setEnabled(!whole && totalMs>0);
    loopCheck->setEnabled(!whole && segValid);
    zoomInButton->setEnabled(totalMs>0);
    zoomOutButton->setEnabled(totalMs>0);
    zoomAllButton->setEnabled(totalMs>0);
    insertSegmentButton->setEnabled(allowInsert && !whole && segValid);

    // Целиком — только голосовой файл из записи и только когда
    // длительность уже проблена (иначе баблу нечего показать).
    // Внешний file:// целиком это сама ссылка, вставлять нечего
    insertFileButton->setEnabled(allowInsert && allowFileInsert &&
                                 fileOk && voiceBase && totalMs>0);

    // Подсказки по состоянию (ошибки плеера не затираем)
    if(!fileOk)
        statusLabel->setText(tr("File not found"));
    else if(totalMs<=0)
        statusLabel->setText(tr("Loading..."));
    else if(whole)
        statusLabel->clear();
    else if(!segValid)
        statusLabel->setText(tr("Mark segment bounds (A/B) or enter time"));
    else
        statusLabel->clear();
}


void AudioTagDialog::onFileChanged(int index)
{
    Q_UNUSED(index);

    // Ручная смена файла: отрезок сбрасывается (пресет уже
    // применен в конструкторе), конец снова авто
    startEdit->blockSignals(true);
    endEdit->blockSignals(true);
    startEdit->setTime(QTime(0, 0));
    endEdit->setTime(QTime(0, 0));
    startEdit->blockSignals(false);
    endEdit->blockSignals(false);

    segTouched=false;
    endTouched=false;

    // Смена файла убивает прогон чужого аудио: сегменты
    // привязаны к файлу, а не к диалогу
    if(transcriptRunner!=nullptr && transcriptRunner->isRunning())
    {
        transcriptRunner->cancel();
        transcribeButton->setText(tr("Transcribe..."));
        statusLabel->setText(QString());
    }

    transcribedHrefValue.clear();
    transcriptSegmentsValue.clear();

    loadCurrentFile();
    refreshSegment();
}


void AudioTagDialog::onPlayToggled(bool checked)
{
    // Стартовая позиция: начало отрезка, если позиция вне его
    // (пауза внутри отрезка продолжается с места, повтор после
    // конца — с начала отрезка, а не файла)
    auto startPosition = [&]() -> qint64
    {
        const qint64 pos=currentPositionMs();
        const bool segValid=segTouched &&
                            isValidSegment(startMs(), endMs(), totalMs);

        if(segValid && (pos<startMs()-500 || pos>=endMs()))
            return startMs();

        if(!segValid && totalMs>0 && pos>=totalMs-200)
            return 0;

        return pos;
    };

    if(useOpusPlayer)
    {
        if(checked)
        {
            playButton->setText(QStringLiteral("■ ")+tr("Pause"));
            opusPlayer->setPosition(startPosition());
            opusPlayer->play();
        }
        else
        {
            playButton->setText(QStringLiteral("▶ ")+tr("Listen"));
            opusPlayer->pause();
        }

        return;
    }

    if(player==nullptr)
        return;

    if(checked)
    {
        playButton->setText(QStringLiteral("■ ")+tr("Pause"));
        player->setPosition(startPosition());
        player->play();
    }
    else
    {
        playButton->setText(QStringLiteral("▶ ")+tr("Listen"));
        player->pause();
    }
}


void AudioTagDialog::onPositionChanged(qint64 positionMs)
{
    wave->setPosition(positionMs);
    timeLabel->setText(VoiceNoteHelper::formatDuration(positionMs)+
                       QStringLiteral(" / ")+
                       VoiceNoteHelper::formatDuration(totalMs));

    // Конец отрезка: с повтором — мотаемся на начало, без —
    // пауза как в конце файла (кнопка снова Слушать, повторный
    // запуск встанет на начало отрезка сам)
    const bool segValid=segTouched &&
                         isValidSegment(startMs(), endMs(), totalMs);

    // Остановка только на ходу: pause() бэкенда может синхронно
    // вернуть positionChanged с той же позицией, и без проверки
    // кнопки цепочка stop→pause→position→stop рекурсировала
    // до переполнения стека (111k кадров, SIGSEGV). Кнопка уже
    // снята первым stopPlayback, повторные эхи сюда не заходят
    if(segValid && positionMs>=endMs() && playButton->isChecked())
    {
        if(loopCheck->isChecked() && loopCheck->isEnabled())
        {
            if(useOpusPlayer)
                opusPlayer->setPosition(startMs());
            else if(player!=nullptr)
                player->setPosition(startMs());

            return;
        }

        stopPlayback();
    }
}


void AudioTagDialog::onDurationChanged(qint64 durationMs)
{
    totalMs=durationMs;
    wave->setTotal(durationMs);
    timeLabel->setText(VoiceNoteHelper::formatDuration(0)+
                       QStringLiteral(" / ")+
                       VoiceNoteHelper::formatDuration(totalMs));

    // Формат под длину: часовые лекции — ч:мм:сс.мс, короткие —
    // м:сс.мс (иначе "5 секунд" легко набрать как "5 минут")
    const QString fmt=durationMs>=3600000 ? QStringLiteral("H:mm:ss.zzz")
                                          : QStringLiteral("m:ss.zzz");
    startEdit->setDisplayFormat(fmt);
    endEdit->setDisplayFormat(fmt);

    // Конец по умолчанию — весь файл (пока пользователь не трогал)
    if(!endTouched && durationMs>0)
    {
        endEdit->blockSignals(true);
        endEdit->setTime(QTime(0, 0).addMSecs(
            static_cast<int>(qMin(durationMs, static_cast<qint64>(86399999)))));
        endEdit->blockSignals(false);
    }

    refreshSegment();
}


void AudioTagDialog::onStateChanged(QMediaPlayer::State state)
{
    if(player==nullptr)
        return;

    // Доиграло до конца: кнопка снова Слушать, волна в начало.
    // Сбрасывается только интерфейс: pause и setPosition в этом
    // месте роняют повторный запуск на части бэкендов
    if(state==QMediaPlayer::StoppedState && playButton->isChecked())
    {
        stopPlayback();
        wave->setPosition(0);
        timeLabel->setText(VoiceNoteHelper::formatDuration(0)+
                           QStringLiteral(" / ")+
                           VoiceNoteHelper::formatDuration(totalMs));
    }
}


void AudioTagDialog::onMediaStatusChanged(QMediaPlayer::MediaStatus status)
{
    if(player==nullptr)
        return;

    // Битый или неподдержанный файл: причина вместо тишины
    if(status==QMediaPlayer::InvalidMedia || status==QMediaPlayer::NoMedia)
    {
        if(player->error()!=QMediaPlayer::NoError)
            statusLabel->setText(player->errorString());
        else
            statusLabel->setText(tr("Can not open file"));

        playButton->setEnabled(false);
    }
    else if(status==QMediaPlayer::LoadedMedia || status==QMediaPlayer::BufferedMedia)
    {
        if(QFileInfo(filePath).isFile())
            updateButtons();
    }
}


void AudioTagDialog::onPlayerError(QMediaPlayer::Error error)
{
    Q_UNUSED(error);

    if(player==nullptr)
        return;

    statusLabel->setText(player->errorString());
    playButton->setEnabled(false);
    stopPlayback();
    playButton->setEnabled(false);
}


void AudioTagDialog::onSliderSeek(qint64 positionMs)
{
    if(useOpusPlayer)
        opusPlayer->setPosition(positionMs);
    else if(player!=nullptr)
        player->setPosition(positionMs);
}


// Начало отрезка с текущей позиции (кнопка A)
void AudioTagDialog::onMarkStart(void)
{
    if(totalMs<=0)
    {
        statusLabel->setText(tr("No duration yet"));
        return;
    }

    const qint64 pos=qBound(0LL, currentPositionMs(), totalMs);

    startEdit->blockSignals(true);
    startEdit->setTime(QTime(0, 0).addMSecs(static_cast<int>(pos)));
    startEdit->blockSignals(false);

    segTouched=true;
    lastTouchedStart=true;

    // Конец раньше начала: тянем за собой на весь хвост
    if(endMs()<=pos)
    {
        endEdit->blockSignals(true);
        endEdit->setTime(QTime(0, 0).addMSecs(static_cast<int>(totalMs)));
        endEdit->blockSignals(false);
        endTouched=true;
    }

    statusLabel->clear();
    refreshSegment();
}


// Конец отрезка на текущей позиции + пауза (кнопка B —
// точка останова: повтор встанет на начало)
void AudioTagDialog::onMarkEnd(void)
{
    if(totalMs<=0)
    {
        statusLabel->setText(tr("No duration yet"));
        return;
    }

    const qint64 pos=qBound(0LL, currentPositionMs(), totalMs);

    endEdit->blockSignals(true);
    endEdit->setTime(QTime(0, 0).addMSecs(static_cast<int>(pos)));
    endEdit->blockSignals(false);

    segTouched=true;
    endTouched=true;
    lastTouchedStart=false;

    stopPlayback();
    statusLabel->clear();
    refreshSegment();
}


// Начало из текущей позиции (кнопка "от курсора")
void AudioTagDialog::onFromStart(void)
{
    onMarkStart();
}


// Конец из текущей позиции (кнопка "от курсора")
void AudioTagDialog::onFromEnd(void)
{
    onMarkEnd();
}


void AudioTagDialog::onNudgeBack(void)
{
    nudgeRangeHelper(-1000);
}


// Вспомогательный сдвиг границы вынесен чтобы кнопки −/+1с
// делили одну реализацию с одним комментарием
void AudioTagDialog::nudgeRangeHelper(qint64 deltaMs)
{
    const bool segValid=segTouched &&
                         isValidSegment(startMs(), endMs(), totalMs);

    if(!segValid || totalMs<=0)
    {
        statusLabel->setText(tr("Mark segment bounds first (A/B)"));
        return;
    }

    if(lastTouchedStart)
    {
        const qint64 start=qBound(0LL, startMs()+deltaMs, endMs()-1);
        startEdit->blockSignals(true);
        startEdit->setTime(QTime(0, 0).addMSecs(static_cast<int>(start)));
        startEdit->blockSignals(false);
    }
    else
    {
        const qint64 end=qBound(startMs()+1, endMs()+deltaMs, totalMs);
        endEdit->blockSignals(true);
        endEdit->setTime(QTime(0, 0).addMSecs(static_cast<int>(end)));
        endEdit->blockSignals(false);
    }

    // Подвинуть позицию к границе чтобы было слышно что правим.
    // Окно едет за границей чтобы она не уходила из вида при зуме
    const qint64 target=lastTouchedStart ? startMs() : endMs();

    if(useOpusPlayer)
        opusPlayer->setPosition(target);
    else if(player!=nullptr)
        player->setPosition(target);

    wave->centerOn(target);

    statusLabel->clear();
    refreshSegment();
}


void AudioTagDialog::onNudgeFwd(void)
{
    nudgeRangeHelper(1000);
}


// Приблизить волну (вокруг позиции или центра окна)
void AudioTagDialog::onZoomIn(void)
{
    wave->zoomIn();
}


// Отдалить волну (до всего файла)
void AudioTagDialog::onZoomOut(void)
{
    wave->zoomOut();
}


// Волна на весь файл (сброс авто-зума)
void AudioTagDialog::onZoomAll(void)
{
    wave->resetView();
}


// Ручная правка полей: отрезок задан, последнее тронутое —
// то поле что меняли
void AudioTagDialog::onRangeEdited(void)
{
    if(sender()==endEdit)
        endTouched=true;

    segTouched=true;
    lastTouchedStart=(sender()==startEdit);

    refreshSegment();
}


void AudioTagDialog::onWholeFileToggled(bool checked)
{
    Q_UNUSED(checked);

    // Режим целиком: отрезок не правится, вставляется файл
    insertSegmentButton->setDefault(!checked);
    insertFileButton->setDefault(checked);

    refreshSegment();
}


// Добавить файл/отрезок в плейлист (выбор плейлиста менюшкой).
// Не закрывает диалог: можно разложить файл по плейлистам
void AudioTagDialog::onAddToPlaylist(void)
{
    // playlists.xml — рядом с mytetra.xml, а не внутри base/
    const QString dataDir=AppContext::instance().appConfig()->storageSection()->get_tetradir();

    QString error;
    QList<PlaylistStorage::Playlist> playlists=PlaylistStorage::load(dataDir, &error);

    QMenu menu(this);

    for(const PlaylistStorage::Playlist &playlist : playlists)
        menu.addAction(playlist.name)->setData(playlist.name);

    menu.addSeparator();
    QAction *newAction=menu.addAction(tr("New playlist..."));

    QAction *chosen=menu.exec(QCursor::pos());

    if(chosen==nullptr)
        return;

    QString targetName=chosen->data().toString();

    if(chosen==newAction || targetName.isEmpty())
    {
        bool ok=false;
        targetName=QInputDialog::getText(this, tr("New playlist"),
                                        tr("Playlist name:"),
                                        QLineEdit::Normal, QString(), &ok);

        if(!ok || targetName.trimmed().isEmpty())
            return;

        targetName=targetName.trimmed();

        PlaylistStorage::Playlist playlist;
        playlist.name=targetName;
        playlists.append(playlist);
    }

    PlaylistStorage::Entry entry;
    entry.fileName=QFileInfo(filePath).fileName();

    const bool segValid=segTouched &&
                         isValidSegment(startMs(), endMs(), totalMs);

    if(segValid)
    {
        entry.hasRange=true;
        entry.startMs=startMs();
        entry.endMs=endMs();
    }

    if(!entry.isValid())
    {
        statusLabel->setText(tr("Nothing to add"));
        return;
    }

    for(PlaylistStorage::Playlist &playlist : playlists)
    {
        if(playlist.name==targetName)
        {
            playlist.entries.append(entry);
            break;
        }
    }

    if(!PlaylistStorage::save(dataDir, playlists, PlaylistStorage::loadLibraries(dataDir), &error))
        statusLabel->setText(error);
    else
        statusLabel->setText(tr("Added to %1").arg(targetName));
}


void AudioTagDialog::onInsertSegment(void)
{
    if(!insertSegmentButton->isEnabled())
        return;

    accept();
}


void AudioTagDialog::onInsertFile(void)
{
    if(!insertFileButton->isEnabled())
        return;

    done(ResultInsertFile);
}


// Финал собственного Opus-проигрывателя
void AudioTagDialog::onOpusFinished(void)
{
    // Доиграло до конца: кнопка снова Слушать, волна в начало
    stopPlayback();
    wave->setPosition(0);
    timeLabel->setText(VoiceNoteHelper::formatDuration(0)+
                       QStringLiteral(" / ")+
                       VoiceNoteHelper::formatDuration(totalMs));
}

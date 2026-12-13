// Opus-качество на QTest (см. 409, 532).
// Порт voiceqprobe: комбо диалога, битрейт писателя, радиокнопки
// настроек, баблы превью. Без QTimer/app.exec: тело выполняется
// синхронно в слотах, processEvents как в пробе.
#include <QtTest>
#include <QApplication>
#include <QDebug>
#include <QSettings>
#include <QDir>
#include <QtMath>
#include <QCheckBox>
#include <QLabel>
#include <QRadioButton>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextFragment>
#include <QTemporaryDir>

#include "libraries/MtComboBox.h"
#include "views/voiceNote/VoiceRecorderDialog.h"
#include "views/appConfigWindow/AppConfigPage_Voice.h"
#include "libraries/OpusFileWriter.h"
#include "libraries/OpusFileReader.h"
#include "libraries/OpusPlayer.h"
#include "libraries/VoiceNoteHelper.h"
#include "libraries/wyedit/formatters/AudioFormatter.h"
#include "libraries/wyedit/formatters/SecretFormatter.h"
#include "views/voiceNote/AudioTagDialog.h"
#include "views/voiceNote/TranscribeEngineDialog.h"
#include "models/appConfig/AppConfig.h"
#include "models/appConfig/AppConfigStorage.h"
#include "models/appConfig/AppConfigUi.h"
#include "models/appConfig/AppConfigFind.h"
#include "models/appConfig/AppConfigSync.h"
#include "models/appConfig/AppConfigCrypto.h"
#include "models/appConfig/AppConfigRecordTable.h"
#include "models/appConfig/AppConfigClipper.h"
#include "models/appConfig/AppConfigServices.h"
#include "models/appConfig/AppConfigGeneral.h"
#include "libraries/AppContext.h"
#include "libraries/GlobalParameters.h"
#include "libraries/FixedParameters.h"
#include "libraries/TrashMonitoring.h"
#include "libraries/WalkHistory.h"
#include "libraries/VisitHistory.h"
#include "libraries/ActionLogger.h"
#include "libraries/ShortcutManager.h"
#include "libraries/PeriodicCheckBase.h"
#include "libraries/PeriodicSyncro.h"
#include "models/appConfig/AppFiles.h"
#include "models/dataBaseConfig/DataBaseConfig.h"

extern AppConfig mytetraConfig;
extern ShortcutManager shortcutManager;

class TestVoice : public QObject
{
    Q_OBJECT

private slots:

    void initTestCase(void);
    void cleanupTestCase(void);

    void bitrates(void);
    void combo(void);
    void checkboxes(void);
    void secretHideKeepsLinks(void);
    void opusPeaks(void);
    void playerAudible(void);
    void writer(void);
    void stereoRead(void);
    void bubbles(void);
    void settingsRadios(void);
    void transcribeChoice(void);

private:

    QTemporaryDir m_tmp;
    QSettings *m_settings=nullptr;
    QString m_voiceDir;
};

void TestVoice::initTestCase(void)
{
    static FixedParameters *fp=new FixedParameters;
    static GlobalParameters *gp=new GlobalParameters;
    static AppFiles *af=new AppFiles;
    static DataBaseConfig *dbc=new DataBaseConfig;
    static TrashMonitoring *tm=new TrashMonitoring;
    static WalkHistory *wh=new WalkHistory;
    static VisitHistory *vh=new VisitHistory;
    static ActionLogger *al=new ActionLogger;
    static PeriodicCheckBase *pcb=new PeriodicCheckBase;
    static PeriodicSyncro *ps=new PeriodicSyncro;
    AppContext::instance().init(fp, gp, &mytetraConfig, af, dbc, tm,
                                wh, vh, al, &shortcutManager, pcb, ps,
                                nullptr, nullptr, &gp->cryptHolder());

    QVERIFY2(m_tmp.isValid(), "QTemporaryDir must be created");

    m_settings=new QSettings(m_tmp.filePath(QStringLiteral("test_voice.ini")),
                             QSettings::IniFormat, this);
    mytetraConfig.m_conf=m_settings;

    AppContext::instance().appConfig()->servicesSection()->set_voiceNoteQuality(3);

    m_voiceDir=m_tmp.filePath(QStringLiteral("voicedir"));
    QVERIFY2(QDir().mkpath(m_voiceDir), "voice dir must be created");
}

void TestVoice::cleanupTestCase(void)
{
    mytetraConfig.m_conf=nullptr;
}

void TestVoice::bitrates(void)
{
    // Статика битрейтов
    QCOMPARE(VoiceRecorderDialog::opusBitrateForQuality(0), 12000);
    QCOMPARE(VoiceRecorderDialog::opusBitrateForQuality(1), 16000);
    QCOMPARE(VoiceRecorderDialog::opusBitrateForQuality(2), 24000);
    QCOMPARE(VoiceRecorderDialog::opusBitrateForQuality(3), 32000);
    QCOMPARE(VoiceRecorderDialog::opusBitrateForQuality(4), 48000);
    QCOMPARE(VoiceRecorderDialog::opusBitrateForQuality(5), 64000);
    QCOMPARE(VoiceRecorderDialog::opusBitrateForQuality(99), 64000);

    // Режим кодирования: средний битрейт (ABR) - аналог
    // constrained VBR ручного писателя, а не фиксированный CBR
    QCOMPARE(VoiceRecorderDialog::encodingMode(), QMultimedia::AverageBitRateEncoding);
}

void TestVoice::combo(void)
{
    QWidget win;
    win.show();

    VoiceRecorderDialog *dlg=new VoiceRecorderDialog(m_voiceDir, &win);

    // Комбо: 6 пунктов, дефолт из конфига
    QCOMPARE(dlg->opusQuality->count(), 6);
    QCOMPARE(dlg->opusQuality->currentIndex(), 3);

    // Хвост пунктов - прикидка веса минуты (кбит/с*60/8): 90..480 Кбайт
    QVERIFY2(dlg->opusQuality->itemText(0).contains(QStringLiteral("90")),
             "first item must mention 90");
    QVERIFY2(dlg->opusQuality->itemText(5).contains(QStringLiteral("480")),
             "last item must mention 480");

    // Смена пункта: конфиг + подпись
    dlg->opusQuality->setCurrentIndex(1);
    QApplication::processEvents();
    QCOMPARE(AppContext::instance().appConfig()->servicesSection()->get_voiceNoteQuality(), 1);
    QVERIFY2(dlg->formatInfoLabel->text().contains(QStringLiteral("16")),
             "info must mention 16");
    dlg->opusQuality->setCurrentIndex(5);
    QApplication::processEvents();
    QCOMPARE(AppContext::instance().appConfig()->servicesSection()->get_voiceNoteQuality(), 5);
    QVERIFY2(dlg->formatInfoLabel->text().contains(QStringLiteral("64")),
             "info must mention 64");

    // MP3 гасит выбор качества
    dlg->mp3Radio->setChecked(true);
    QApplication::processEvents();
    QVERIFY2(!dlg->opusQuality->isEnabled(), "opus combo must disable on mp3");

    delete dlg;
}

void TestVoice::checkboxes(void)
{
    QWidget win;
    win.show();

    // Чистые дефолты: авто-транскрипция стоит, секрет снят
    m_settings->remove(QStringLiteral("voiceNoteAutoTranscribe"));
    m_settings->remove(QStringLiteral("voiceNoteHideTranscriptSecret"));

    VoiceRecorderDialog *dlg=new VoiceRecorderDialog(m_voiceDir, &win);
    QVERIFY2(dlg->autoTranscribeCheck->isChecked(),
             "auto-transcribe must be on by default");
    QVERIFY2(!dlg->hideTranscriptSecretCheck->isChecked(),
             "hide-as-secret must be off by default");
    QVERIFY(dlg->autoTranscribe());
    QVERIFY(!dlg->hideTranscriptSecret());

    // Переключения: живые флаги + конфиг следуют за галочками
    dlg->autoTranscribeCheck->setChecked(false);
    QApplication::processEvents();
    QVERIFY(!dlg->autoTranscribe());
    QCOMPARE(AppContext::instance().appConfig()->servicesSection()->get_voiceNoteAutoTranscribe(),
             false);
    dlg->autoTranscribeCheck->setChecked(true);
    QApplication::processEvents();
    QVERIFY(dlg->autoTranscribe());
    QCOMPARE(AppContext::instance().appConfig()->servicesSection()->get_voiceNoteAutoTranscribe(),
             true);

    dlg->hideTranscriptSecretCheck->setChecked(true);
    QApplication::processEvents();
    QVERIFY(dlg->hideTranscriptSecret());
    QCOMPARE(AppContext::instance().appConfig()->servicesSection()->get_voiceNoteHideTranscriptSecret(),
             true);
    dlg->hideTranscriptSecretCheck->setChecked(false);
    QApplication::processEvents();
    QVERIFY(!dlg->hideTranscriptSecret());

    delete dlg;
}

void TestVoice::secretHideKeepsLinks(void)
{
    // Прятание расшифровки: обычный текст закрашивается как секрет,
    // а явные ссылки html (TOC/файл в стабе) переживают со своим href
    QTextDocument doc;
    QTextCursor cursor(&doc);
    cursor.insertHtml(QStringLiteral("<p>plain <a href=\"voicenote://v.opus#t=1,2\">0:01</a></p>"));

    AudioFormatter::hideRangeAsSecret(&doc, 0, doc.characterCount()-1);

    bool plainSecret=false;
    bool linkKept=false;
    for(QTextBlock block=doc.firstBlock(); block.isValid(); block=block.next())
        for(QTextBlock::iterator it=block.begin(); !it.atEnd(); ++it)
        {
            const QTextFragment frag=it.fragment();
            if(!frag.isValid())
                continue;
            const QString text=frag.text();
            if(text.contains(QStringLiteral("plain")))
                plainSecret=SecretFormatter::isSecretFormat(frag.charFormat());
            if(frag.charFormat().isAnchor() &&
               frag.charFormat().anchorHref().startsWith(QStringLiteral("voicenote://")))
                linkKept=true;
        }
    QVERIFY2(plainSecret, "plain text must be painted as secret");
    QVERIFY2(linkKept, "explicit html link must keep its href");
}

void TestVoice::opusPeaks(void)
{
    // Настоящие пики: синус 440 Гц моно — размах есть, симметрия есть.
    // Тишина писателя (нули) дала бы плоскую линию, поэтому свой файл
    OpusFileWriter w;
    QVERIFY2(w.open(m_tmp.filePath(QStringLiteral("sine.opus")), 48000),
             "opus writer must open");
    short buf[960];
    for(int f=0; f<100; ++f)
    {
        for(int i=0; i<960; ++i)
            buf[i]=static_cast<short>(20000.0*qSin(2.0*M_PI*440.0*i/48000.0));
        w.writePcm(buf, 960);
    }
    w.close();

    QVector<float> mins, maxs;
    QVERIFY2(WaveStrip::computeOpusPeaks(m_tmp.filePath(QStringLiteral("sine.opus")),
                                         64, mins, maxs),
             "peaks must compute");
    QCOMPARE(mins.size(), 64);
    QCOMPARE(maxs.size(), 64);

    bool swung=false;
    for(int b=0; b<64; ++b)
    {
        QVERIFY2(mins[b]<=maxs[b], "min must not exceed max");
        QVERIFY2(maxs[b]<=1.0f && mins[b]>=-1.0f, "peaks must be normalized");
        if(maxs[b]-mins[b]>0.2f)
            swung=true;
    }
    QVERIFY2(swung, "sine must swing");

    // Тихий синус (пик ~0.09) автогейн должен вытянуть до видимого
    OpusFileWriter w2;
    QVERIFY2(w2.open(m_tmp.filePath(QStringLiteral("quiet.opus")), 48000),
             "opus writer must open");
    for(int f=0; f<100; ++f)
    {
        for(int i=0; i<960; ++i)
            buf[i]=static_cast<short>(3000.0*qSin(2.0*M_PI*440.0*i/48000.0));
        w2.writePcm(buf, 960);
    }
    w2.close();

    QVERIFY2(WaveStrip::computeOpusPeaks(m_tmp.filePath(QStringLiteral("quiet.opus")),
                                         64, mins, maxs),
             "quiet peaks must compute");
    bool loud=false;
    for(int b=0; b<64; ++b)
    {
        QVERIFY2(maxs[b]<=1.0f && mins[b]>=-1.0f, "peaks must be normalized");
        if(maxs[b]-mins[b]>0.2f)
            loud=true;
    }
    QVERIFY2(loud, "quiet must be boosted by autogain");

    // Мусор — отказ без падения, корзины пустые, причина есть
    QString peakError;
    QVERIFY(!WaveStrip::computeOpusPeaks(m_tmp.filePath(QStringLiteral("nope.opus")),
                                         64, mins, maxs, &peakError));
    QVERIFY(mins.isEmpty());
    QVERIFY(maxs.isEmpty());
    QVERIFY(!peakError.isEmpty());
}

void TestVoice::playerAudible(void)
{
    // Волна убегала от звука на длину буфера: слышимая позиция —
    // прочитанное минус неслышанный хвост. 48 кГц моно 16 бит:
    // 200 мс буфера = 19200 байт
    const int bytesPerSec=48000*1*2;
    QCOMPARE(OpusPlayer::audiblePosition(1000, 19200, bytesPerSec), 800LL);
    // Хвост длиннее прочитанного — стоим на нуле, не уходим в минус
    QCOMPARE(OpusPlayer::audiblePosition(100, 19200, bytesPerSec), 0LL);
    // Пустой буфер и мусорные параметры — как раньше, без поправки
    QCOMPARE(OpusPlayer::audiblePosition(1000, 0, bytesPerSec), 1000LL);
    QCOMPARE(OpusPlayer::audiblePosition(1000, 19200, 0), 1000LL);
}

void TestVoice::writer(void)
{
    // Писатель: профиль доходит до файла
    OpusFileWriter w;
    w.setTargetBitrate(
        VoiceRecorderDialog::qualityProfile(
            VoiceRecorderDialog::VoiceFormatOpus).bitRate);
    QVERIFY2(w.open(m_tmp.filePath(QStringLiteral("q64.opus")), 48000),
             "opus writer must open");
    short buf[960]={0};
    for(int f=0; f<50; ++f)
        w.writePcm(buf, 960);
    w.close();
}

void TestVoice::stereoRead(void)
{
    // fix/539: стерео-формула фида: maxFrames делится на channels,
    // preskip считается во фреймах. Здесь - roundtrip моно-файла
    // через ридер без переполнения буфера
    OpusFileReader r;
    QVERIFY2(r.open(m_tmp.filePath(QStringLiteral("q64.opus"))),
             "opus reader must open written file");
    QVERIFY2(r.channels()>=1, "channels must be known");
    QVERIFY2(r.durationMs()>=0, "duration must be known");
    short out[960*2]={0};
    const int got=r.readPcm(out, 960);
    QVERIFY2(got>=0, "readPcm must not fail");
    r.close();
}

void TestVoice::bubbles(void)
{
    // Баблы: round-trip ссылок для превью истории голосовых.
    // Превью делает setHtml версии + materialize, отмена -
    // setHtml исходника + materialize: обе опираются на это
    QTextDocument doc;
    doc.setHtml(QStringLiteral("<p>hi <a href=\"voicenote://v.opus\">[voice 0:10]</a></p>"));
    QVERIFY2(VoiceNoteHelper::hasVoiceLinks(&doc), "voice link must be seen");
    QCOMPARE(VoiceNoteHelper::materializeVoiceLinks(&doc), 1);
    bool bubble=false;
    for(QTextBlock block=doc.firstBlock(); block.isValid(); block=block.next())
        for(QTextBlock::iterator it=block.begin(); !it.atEnd(); ++it)
            if(it.fragment().isValid() &&
               it.fragment().charFormat().objectType()==VoiceNoteHelper::BubbleObjectType)
                bubble=true;
    QVERIFY2(bubble, "bubble must be materialized");
    QCOMPARE(VoiceNoteHelper::dematerializeBubbles(&doc), 1);
    QVERIFY2(VoiceNoteHelper::hasVoiceLinks(&doc), "voice link must be back");
}

void TestVoice::settingsRadios(void)
{
    // Настройки: радиокнопки пишут конфиг
    AppConfigPage_Voice page;
    auto findRadio=[&](const QString &text)
    {
        for(QRadioButton *r : page.findChildren<QRadioButton *>())
            if(r->text()==text)
                return r;
        return (QRadioButton *)nullptr;
    };
    QRadioButton *low=findRadio(QStringLiteral("Extra low (16 kbit/s), 1 minute ~ 120 KB"));
    QRadioButton *extra=findRadio(QStringLiteral("Extra high (64 kbit/s), 1 minute ~ 480 KB"));
    QVERIFY2(low!=nullptr && extra!=nullptr, "quality radios must exist");

    low->setChecked(true);
    QApplication::processEvents();
    page.applyChanges();
    QCOMPARE(AppContext::instance().appConfig()->servicesSection()->get_voiceNoteQuality(), 1);

    extra->setChecked(true);
    page.applyChanges();
    QCOMPARE(AppContext::instance().appConfig()->servicesSection()->get_voiceNoteQuality(), 5);
}

void TestVoice::transcribeChoice(void)
{
    // Выбор ручной расшифровки живет отдельно от микрофона (feat/311):
    // мусор сбрасывается в fast, микрофонный ключ не трогается
    AppConfigServices *services=AppContext::instance().appConfig()->servicesSection();
    services->set_voiceNoteTranscribeChoice(QStringLiteral("blah"));
    QCOMPARE(services->get_voiceNoteTranscribeChoice(), QStringLiteral("fast"));
    QCOMPARE(services->get_voiceNoteTranscribeEngine(), QStringLiteral("fast"));

    services->set_voiceNoteTranscribeChoice(QStringLiteral("accurate"));
    QCOMPARE(services->get_voiceNoteTranscribeChoice(), QStringLiteral("accurate"));
    QCOMPARE(services->get_voiceNoteTranscribeEngine(), QStringLiteral("fast"));

    // Начальная позиция окна — запомненная (без показа: только конструктор)
    TranscribeEngineDialog dlg;
    QCOMPARE(dlg.selectedEngine(), QStringLiteral("accurate"));

    // Галочка меток (feat/315): начальная — из общей настройки
    services->set_voiceNoteTimeLabels(false);
    TranscribeEngineDialog dlgNoLabels;
    QVERIFY(!dlgNoLabels.isTimeLabels());
    services->set_voiceNoteTimeLabels(true);
    TranscribeEngineDialog dlgLabels;
    QVERIFY(dlgLabels.isTimeLabels());

    services->set_voiceNoteTranscribeChoice(QStringLiteral("fast"));
}

QTEST_MAIN(TestVoice)

#include "test_voice.moc"

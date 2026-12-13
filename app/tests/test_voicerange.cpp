// Диапазоны аудио #t=start,end (см. feat/274).
// Чистая логика VoiceNoteHelper без AppContext и виджетов:
// парсинг фрагмента, сборка ссылок, тексты, резолв путей.
// linkText/linkTextRange/parseDuration/formatDuration лежат рядом
// и тоже покрыты: на них держится текст бабла и его длительность.
#include <QtTest>
#include <QApplication>
#include <QSignalSpy>
#include <QPushButton>
#include <QCheckBox>
#include <QTemporaryFile>
#include <QTimeEdit>
#include <QTime>

#include "libraries/VoiceNoteHelper.h"
#include "views/voiceNote/AudioTagDialog.h"


class TestVoiceRange : public QObject
{
    Q_OBJECT

private slots:

    // Базовый формат без диапазона — как раньше
    void plainHrefUnchanged(void)
    {
        const QString href=QStringLiteral("voicenote://voice-20261202-000738.opus");

        QVERIFY(VoiceNoteHelper::isVoiceHref(href));
        QCOMPARE(VoiceNoteHelper::fileNameFromHref(href),
                 QStringLiteral("voice-20261202-000738.opus"));
        QCOMPARE(VoiceNoteHelper::stripRange(href), href);
        QVERIFY(!VoiceNoteHelper::rangeFromHref(href).has);
    }

    // Диапазон парсится, имя файла — без фрагмента
    void rangeParses(void)
    {
        const QString href=QStringLiteral("voicenote://lecture.opus#t=120000,300000");
        const VoiceNoteHelper::Range range=VoiceNoteHelper::rangeFromHref(href);

        QVERIFY(range.has);
        QCOMPARE(range.startMs, 120000LL);
        QCOMPARE(range.endMs, 300000LL);
        QCOMPARE(VoiceNoteHelper::stripRange(href),
                 QStringLiteral("voicenote://lecture.opus"));
        QCOMPARE(VoiceNoteHelper::fileNameFromHref(href),
                 QStringLiteral("lecture.opus"));
    }

    // Битые диапазоны — не диапазон (играет весь файл, как раньше)
    void brokenRangeIsIgnored(void)
    {
        // нет запятой
        QVERIFY(!VoiceNoteHelper::rangeFromHref(QStringLiteral("voicenote://a.opus#t=120000")).has);
        // конец раньше начала
        QVERIFY(!VoiceNoteHelper::rangeFromHref(QStringLiteral("voicenote://a.opus#t=300000,120000")).has);
        // конец равен началу
        QVERIFY(!VoiceNoteHelper::rangeFromHref(QStringLiteral("voicenote://a.opus#t=5000,5000")).has);
        // отрицательное начало
        QVERIFY(!VoiceNoteHelper::rangeFromHref(QStringLiteral("voicenote://a.opus#t=-5,5000")).has);
        // мусор вместо чисел
        QVERIFY(!VoiceNoteHelper::rangeFromHref(QStringLiteral("voicenote://a.opus#t=ab,cd")).has);
        // пустой фрагмент
        QVERIFY(!VoiceNoteHelper::rangeFromHref(QStringLiteral("voicenote://a.opus#t=")).has);
    }

    // Хэш оригинала (feat/278): #t=s,e&h=hex и голый #h=hex.
    // Битый h роняет только проверку, не диапазон
    void audioHashParses(void)
    {
        const VoiceNoteHelper::Range ranged=
            VoiceNoteHelper::rangeFromHref(QStringLiteral("voicenote://lecture.opus#t=120000,300000&h=abcdef1234567890"));

        QVERIFY(ranged.has);
        QCOMPARE(ranged.startMs, 120000LL);
        QCOMPARE(ranged.endMs, 300000LL);
        QCOMPARE(ranged.audioHash, QStringLiteral("abcdef1234567890"));

        // регистр приводится к нижнему
        QCOMPARE(VoiceNoteHelper::rangeFromHref(QStringLiteral("voicenote://a.opus#t=1,2&h=ABCDEF1234567890")).audioHash,
                 QStringLiteral("abcdef1234567890"));

        // голый хэш без диапазона: диапазона нет, хэш есть
        const VoiceNoteHelper::Range bare=
            VoiceNoteHelper::rangeFromHref(QStringLiteral("voicenote://a.opus#h=abcdef1234567890"));

        QVERIFY(!bare.has);
        QCOMPARE(bare.audioHash, QStringLiteral("abcdef1234567890"));

        // битый h — диапазон жив, хэша нет
        const VoiceNoteHelper::Range brokenHash=
            VoiceNoteHelper::rangeFromHref(QStringLiteral("voicenote://a.opus#t=1,2&h=xyz"));

        QVERIFY(brokenHash.has);
        QVERIFY(brokenHash.audioHash.isEmpty());

        // неизвестный &... — диапазон жив, хэша нет
        const VoiceNoteHelper::Range unknownExtra=
            VoiceNoteHelper::rangeFromHref(QStringLiteral("voicenote://a.opus#t=1,2&x=9"));

        QVERIFY(unknownExtra.has);
        QVERIFY(unknownExtra.audioHash.isEmpty());

        // #h= режется из имени и пути, как #t=
        QCOMPARE(VoiceNoteHelper::stripRange(QStringLiteral("voicenote://a.opus#h=abcdef1234567890")),
                 QStringLiteral("voicenote://a.opus"));
        QCOMPARE(VoiceNoteHelper::fileNameFromHref(QStringLiteral("voicenote://a.opus#h=abcdef1234567890")),
                 QStringLiteral("a.opus"));
    }

    // Сборка ссылок с хэшем
    void makeHashHref(void)
    {
        // отрезок + хэш
        QCOMPARE(VoiceNoteHelper::makeRangeHref(QStringLiteral("voicenote://lecture.opus"), 120000, 300000,
                                                QStringLiteral("abcdef1234567890")),
                 QStringLiteral("voicenote://lecture.opus#t=120000,300000&h=abcdef1234567890"));
        // голый хэш
        QCOMPARE(VoiceNoteHelper::makeHashHref(QStringLiteral("voicenote://a.opus"),
                                               QStringLiteral("abcdef1234567890")),
                 QStringLiteral("voicenote://a.opus#h=abcdef1234567890"));
        // повторная сборка не дублирует фрагмент
        QCOMPARE(VoiceNoteHelper::makeRangeHref(QStringLiteral("voicenote://a.opus#t=0,1&h=00"),
                                                1, 2, QStringLiteral("abcdef1234567890")),
                 QStringLiteral("voicenote://a.opus#t=1,2&h=abcdef1234567890"));
        // битый хэш — без фрагмента хэша
        QCOMPARE(VoiceNoteHelper::makeRangeHref(QStringLiteral("voicenote://a.opus"), 1, 2,
                                                QStringLiteral("xyz")),
                 QStringLiteral("voicenote://a.opus#t=1,2"));
        QCOMPARE(VoiceNoteHelper::makeHashHref(QStringLiteral("voicenote://a.opus"),
                                               QStringLiteral("xyz")),
                 QStringLiteral("voicenote://a.opus"));
    }

    // SHA-256 файла: известный вектор, первые 16 hex
    void fileHashShort16(void)
    {
        QTemporaryFile tmpFile;

        QVERIFY(tmpFile.open());
        tmpFile.write("abc");
        tmpFile.close();

        // SHA-256("abc") = ba7816bf8f01cfea...
        QCOMPARE(VoiceNoteHelper::fileHashShort16(tmpFile.fileName()),
                 QStringLiteral("ba7816bf8f01cfea"));
        // нет файла — пусто
        QVERIFY(VoiceNoteHelper::fileHashShort16(tmpFile.fileName()+QStringLiteral(".none")).isEmpty());
    }

    // Канон h: 8..64 hex, нижний регистр, иначе пусто
    void canonAudioHash(void)
    {
        QCOMPARE(VoiceNoteHelper::canonAudioHash(QStringLiteral("ABCDEF1234567890")),
                 QStringLiteral("abcdef1234567890"));
        QVERIFY(VoiceNoteHelper::canonAudioHash(QStringLiteral("ab12")).isEmpty());
        QVERIFY(VoiceNoteHelper::canonAudioHash(QStringLiteral("xyz")).isEmpty());
        QVERIFY(VoiceNoteHelper::canonAudioHash(QString()).isEmpty());
    }

    // Сборка ссылки из базы и диапазона
    void makeRangeHref(void)
    {
        QCOMPARE(VoiceNoteHelper::makeRangeHref(QStringLiteral("voicenote://lecture.opus"), 120000, 300000),
                 QStringLiteral("voicenote://lecture.opus#t=120000,300000"));
        // повторная сборка не дублирует фрагмент
        QCOMPARE(VoiceNoteHelper::makeRangeHref(QStringLiteral("voicenote://lecture.opus#t=0,1000"), 120000, 300000),
                 QStringLiteral("voicenote://lecture.opus#t=120000,300000"));
        // невалидный диапазон — голая база
        QCOMPARE(VoiceNoteHelper::makeRangeHref(QStringLiteral("voicenote://lecture.opus"), 300000, 120000),
                 QStringLiteral("voicenote://lecture.opus"));
    }

    // Текст ссылки отрезка
    void linkTextRange(void)
    {
        QCOMPARE(VoiceNoteHelper::linkTextRange(120000, 300000),
                 QStringLiteral("[voice 2:00-5:00]"));
        QCOMPARE(VoiceNoteHelper::linkTextRange(0, 7000),
                 QStringLiteral("[voice 0:00-0:07]"));
        QCOMPARE(VoiceNoteHelper::linkText(7000),
                 QStringLiteral("[voice 0:07]"));
    }

    // file://-аудио с диапазоном — инлайн-бабл (ручной перенос),
    // без диапазона — как раньше (внешний плеер, не бабл)
    void fileAudioRangeIsBubble(void)
    {
        const QString ranged=QStringLiteral("file:///storage/music/lecture.mp3#t=60000,120000");
        const QString plain=QStringLiteral("file:///storage/music/lecture.mp3");
        const QString text=QStringLiteral("file:///storage/music/notes.txt#t=1000,2000");

        QVERIFY(!VoiceNoteHelper::isVoiceHref(ranged));
        QVERIFY(VoiceNoteHelper::isAudioFileHref(ranged));
        QVERIFY(VoiceNoteHelper::isBubbleHref(ranged));
        QVERIFY(!VoiceNoteHelper::isBubbleHref(plain));
        QVERIFY(!VoiceNoteHelper::isAudioFileHref(text));
        QVERIFY(!VoiceNoteHelper::isBubbleHref(text));

        // Видео (feat/313): тот же гейт, расшифровка по звуковой дорожке.
        // Регистр не важен, mov — тоже (синк с SemanticChunker)
        QVERIFY(VoiceNoteHelper::isAudioFileHref(
            QStringLiteral("file:///storage/video/lecture.MP4#t=1000,2000")));
        QVERIFY(VoiceNoteHelper::isAudioFileHref(
            QStringLiteral("file:///storage/video/clip.mkv#t=1000,2000")));
        QVERIFY(VoiceNoteHelper::isAudioFileHref(
            QStringLiteral("file:///storage/video/clip.mov")));
        QVERIFY(VoiceNoteHelper::isAudioFileHref(
            QStringLiteral("file:///storage/video/clip.webm")));
        QVERIFY(VoiceNoteHelper::isAudioFileHref(
            QStringLiteral("file:///storage/video/clip.avi")));
        QVERIFY(VoiceNoteHelper::isBubbleHref(
            QStringLiteral("file:///storage/video/lecture.mp4#t=60000,120000")));
        QVERIFY(!VoiceNoteHelper::isAudioFileHref(
            QStringLiteral("file:///storage/video/clip.mp4s")));
        // Локальный путь — без фрагмента, обычный путь с пробелами ест
        QCOMPARE(VoiceNoteHelper::localPathFromHref(
                     QStringLiteral("file:///storage/my%20music/a.mp3#t=1000,2000")),
                 QStringLiteral("/storage/my music/a.mp3"));
        QCOMPARE(VoiceNoteHelper::stripRange(plain), plain);
    }

    // Резолв путей: voicenote — каталогом записи, file — локальным путем
    void resolveFilePath(void)
    {
        QCOMPARE(VoiceNoteHelper::resolveFilePath(
                     QStringLiteral("/base/rec"),
                     QStringLiteral("voicenote://lecture.opus#t=1000,2000")),
                 QStringLiteral("/base/rec/lecture.opus"));
        QCOMPARE(VoiceNoteHelper::resolveFilePath(
                     QStringLiteral("/base/rec"),
                     QStringLiteral("file:///storage/music/a.mp3#t=1000,2000")),
                 QStringLiteral("/storage/music/a.mp3"));
        // чужой схеме тут нечего делать
        QVERIFY(VoiceNoteHelper::resolveFilePath(
                    QStringLiteral("/base/rec"),
                    QStringLiteral("https://example.com/a.mp3#t=1,2")).isEmpty());
    }

    // attach://-аудио (feat/310): вложение с аудио-расширением —
    // аудио-меню, резолв — каталогом записи + внутреннее имя
    void attachAudioHref(void)
    {
        const QString audio=QStringLiteral("attach://rec-20261213-120000.opus");
        const QString ranged=QStringLiteral("attach://lecture.mp3#t=60000,120000");
        const QString text=QStringLiteral("attach://notes.txt");
        const QString img=QStringLiteral("attach://photo.png");

        // Не голос и не file — своя ветка, меню то же
        QVERIFY(!VoiceNoteHelper::isVoiceHref(audio));
        QVERIFY(!VoiceNoteHelper::isAudioFileHref(audio));
        QVERIFY(VoiceNoteHelper::isAttachAudioHref(audio));
        QVERIFY(VoiceNoteHelper::isAttachAudioHref(ranged));
        QVERIFY(!VoiceNoteHelper::isAttachAudioHref(text));
        QVERIFY(!VoiceNoteHelper::isAttachAudioHref(img));
        QVERIFY(!VoiceNoteHelper::isAttachAudioHref(QString()));
        // Видео (feat/313): attach mp4/mov — тоже аудио-меню
        QVERIFY(VoiceNoteHelper::isAttachAudioHref(
            QStringLiteral("attach://lecture.mp4")));
        QVERIFY(VoiceNoteHelper::isAttachAudioHref(
            QStringLiteral("attach://clip.MOV#t=1000,2000")));
        QVERIFY(!VoiceNoteHelper::isAttachAudioHref(
            QStringLiteral("attach://clip.mp4s")));
        // Пустое имя и мусор вместо расширения — не аудио
        QVERIFY(!VoiceNoteHelper::isAttachAudioHref(QStringLiteral("attach://")));
        QVERIFY(!VoiceNoteHelper::isAttachAudioHref(QStringLiteral("attach://noext")));

        // Внутреннее имя — без фрагмента диапазона
        QCOMPARE(VoiceNoteHelper::attachFileNameFromHref(ranged),
                 QStringLiteral("lecture.mp3"));
        QVERIFY(VoiceNoteHelper::attachFileNameFromHref(
                    QStringLiteral("file:///x/a.mp3")).isEmpty());

        // Резолв — каталог записи + внутреннее имя
        QCOMPARE(VoiceNoteHelper::resolveFilePath(
                     QStringLiteral("/base/rec"), ranged),
                 QStringLiteral("/base/rec/lecture.mp3"));
        QVERIFY(VoiceNoteHelper::resolveFilePath(
                    QStringLiteral("/base/rec"),
                    QStringLiteral("attach://")).isEmpty());
        QVERIFY(VoiceNoteHelper::resolveFilePath(
                    QString(), audio).isEmpty());
    }

    // Чистый валидатор отрезка единого диалога: отрезок валиден
    // только внутри известной длительности
    void segmentValidator(void)
    {
        QVERIFY(AudioTagDialog::isValidSegment(0, 7000, 7000));
        QVERIFY(AudioTagDialog::isValidSegment(120000, 300000, 300000));
        // без длительности валидного отрезка не бывает
        QVERIFY(!AudioTagDialog::isValidSegment(0, 7000, 0));
        QVERIFY(!AudioTagDialog::isValidSegment(0, 7000, -1));
        // пустой, назад, минус, за край
        QVERIFY(!AudioTagDialog::isValidSegment(5000, 5000, 7000));
        QVERIFY(!AudioTagDialog::isValidSegment(7000, 5000, 9000));
        QVERIFY(!AudioTagDialog::isValidSegment(-5, 5000, 9000));
        QVERIFY(!AudioTagDialog::isValidSegment(0, 8000, 7000));
    }

    // Регрессия зацикливания конца отрезка: pause() бэкенда может
    // синхронно вернуть positionChanged с той же позицией — без
    // проверки "на ходу" цепочка stop-pause-position-stop
    // рекурсировала до SIGSEGV (111k кадров). На сломанном коде
    // этот тест не возвращался
    void segmentEndNoRecursion(void)
    {
        AudioTagDialog dialog(QStringLiteral("/nonexistent-workdir"),
                              QString(), -1, -1);

        dialog.totalMs=60000;
        dialog.segTouched=true;
        dialog.wholeCheck->setChecked(false);
        dialog.startEdit->setTime(QTime(0, 0));
        dialog.endEdit->setTime(QTime(0, 0).addMSecs(30000));

        // "Играет": toggled глушим чтобы не трогать пустой плеер,
        // важен только флаг кнопки для проверки "на ходу"
        dialog.playButton->blockSignals(true);
        dialog.playButton->setChecked(true);
        dialog.playButton->blockSignals(false);

        // Позиция за концом на ходу: одна остановка, возврат
        dialog.onPositionChanged(40000);
        QVERIFY(!dialog.playButton->isChecked());

        // Эхо позиции на паузе: повторного pause нет, возврат
        dialog.onPositionChanged(40000);
        QVERIFY(!dialog.playButton->isChecked());
    }

    // Дым единого диалога без медиа: пресет помнится, кнопки
    // погашены пока нет файла и длительности
    void dialogSmoke(void)
    {
        AudioTagDialog dialog(QStringLiteral("/nonexistent-workdir"),
                              QString(),
                              120000, 300000);

        QCOMPARE(dialog.startMs(), 120000LL);
        QCOMPARE(dialog.endMs(), 300000LL);
        QVERIFY(!dialog.isSegmentInsertEnabled());
        QVERIFY(!dialog.isFileInsertEnabled());
    }

    // Зум волны: сик идет в окно просмотра, а не в весь файл
    void waveZoom(void)
    {
        WaveStrip strip;
        strip.setTotal(60000);
        strip.resize(208, 86);
        strip.show();
        QVERIFY(QTest::qWaitForWindowExposed(&strip, 1000));

        QSignalSpy spy(&strip, &WaveStrip::seekRequested);
        strip.setViewWindow(10000, 20000);

        // Центр полосы — середина окна (15000), не файла (30000)
        QTest::mouseClick(&strip, Qt::LeftButton,
                          Qt::NoModifier, QPoint(104, 43));
        QCOMPARE(spy.count(), 1);
        QVERIFY(qAbs(spy.at(0).at(0).toLongLong()-15000)<500);
    }
};


QTEST_MAIN(TestVoiceRange)
#include "test_voicerange.moc"

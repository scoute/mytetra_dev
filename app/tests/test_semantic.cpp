// Математика семантического движка (feat/280): Dense + косинус.
// Чистая логика без сети и индекса: applyDense и cosineScore —
// статики, сайдкар и SQLite в тест не ходят. Паритет с эталоном
// (probe, cos 0.9995 vs sentence-transformers) проверен живьем
// в kasya-probe, здесь — инварианты формулы.
#include <QtTest>
#include <QApplication>
#include <QtMath>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>

#include "libraries/SemanticSearchEngine.h"
#include "libraries/SemanticIndexer.h"
#include "views/semanticSearch/SemanticIndexDialog.h"


// DIM захардкожен в движке (Кася: 768)
static const int D=SemanticSearchEngine::DIM;


class TestSemantic : public QObject
{
    Q_OBJECT

private slots:

    // Косинус одинаковых нормированных векторов равен 1
    void cosineIdentical(void)
    {
        QVector<float> a(D, 0.0f);
        a[0]=0.6f; a[1]=0.8f; // уже нормирован
        QCOMPARE(SemanticSearchEngine::cosineScore(a.constData(), a.constData(), D),
                 1.0f);
    }

    // Ортогональные вектора дают 0
    void cosineOrthogonal(void)
    {
        QVector<float> a(D, 0.0f), b(D, 0.0f);
        a[0]=1.0f; b[1]=1.0f;
        QCOMPARE(SemanticSearchEngine::cosineScore(a.constData(), b.constData(), D),
                 0.0f);
    }

    // Противоположные вектора дают -1
    void cosineOpposite(void)
    {
        QVector<float> a(D, 0.0f), b(D, 0.0f);
        a[0]=1.0f; b[0]=-1.0f;
        QCOMPARE(SemanticSearchEngine::cosineScore(a.constData(), b.constData(), D),
                 -1.0f);
    }

    // Dense с W=2I, b=0: направление сохраняется, длина становится 1.
    // Масштаб 2 выбран специально: ловит пропущенную норму
    // (без нормы длина была бы 2, а не 1)
    void denseScaledIdentity(void)
    {
        QVector<float> raw(D, 0.0f);
        raw[0]=3.0f; raw[1]=4.0f;
        QVector<float> w(D*D, 0.0f);
        for(int i=0; i<D; i++)
            w[i*D+i]=2.0f;
        QVector<float> b(D, 0.0f);

        QVector<float> out=SemanticSearchEngine::applyDense(raw, w, b);
        QCOMPARE(out.size(), D);
        QVERIFY(qAbs(out[0]-0.6f)<1e-5f);
        QVERIFY(qAbs(out[1]-0.8f)<1e-5f);
        for(int i=2; i<D; i++)
            QCOMPARE(out[i], 0.0f);
    }

    // Смещение применяется до нормы: W=I, b=(1,0,...) сдвигает вектор
    void denseBiasShifts(void)
    {
        QVector<float> raw(D, 0.0f);
        QVector<float> w(D*D, 0.0f);
        for(int i=0; i<D; i++)
            w[i*D+i]=1.0f;
        QVector<float> b(D, 0.0f);
        b[0]=1.0f;

        QVector<float> out=SemanticSearchEngine::applyDense(raw, w, b);
        // y = (1,0,...), норма 1
        QCOMPARE(out[0], 1.0f);
    }

    // Выход всегда единичной длины, даже для вырожденного входа
    void denseOutputIsUnit(void)
    {
        QVector<float> raw(D, 0.01f);
        QVector<float> w(D*D, 0.0f);
        for(int i=0; i<D; i++)
            w[i*D+i]=static_cast<float>(i+1);
        QVector<float> b(D, 0.5f);

        QVector<float> out=SemanticSearchEngine::applyDense(raw, w, b);
        double norm=0.0;
        for(int i=0; i<D; i++)
            norm+=static_cast<double>(out[i])*out[i];
        QVERIFY2(qAbs(norm-1.0)<1e-6, qPrintable(QString::number(norm)));
    }

    // Парсер строки прогресса эмбеддинга из probe-скрипта
    void progressLineOk(void)
    {
        int done=-1, total=-1;
        QVERIFY(SemanticIndexDialog::parseEmbedProgress(QStringLiteral("  176/235 (79 s)"), done, total));
        QCOMPARE(done, 176);
        QCOMPARE(total, 235);
    }

    // Мусор в логе прогрессом не считается: summary-строки чанкера
    // и варнинги молча пропускаются, бар не дергается
    void progressLineGarbage(void)
    {
        int done=-1, total=-1;
        QVERIFY(!SemanticIndexDialog::parseEmbedProgress(QStringLiteral("заметок проиндексировано: 38, чанков: 245"), done, total));
        QVERIFY(!SemanticIndexDialog::parseEmbedProgress(QStringLiteral("батч 208 битый"), done, total));
        QVERIFY(!SemanticIndexDialog::parseEmbedProgress(QString(), done, total));
    }

    // Вырожденные дроби отбрасываются: ноль в знаменателе и done>total
    // (невозможный прогресс хуже отсутствия прогресса)
    void progressLineDegenerate(void)
    {
        int done=-1, total=-1;
        QVERIFY(!SemanticIndexDialog::parseEmbedProgress(QStringLiteral("  5/0 (1 s)"), done, total));
        QVERIFY(!SemanticIndexDialog::parseEmbedProgress(QStringLiteral("  300/235 (79 s)"), done, total));
    }

    // ETA-формат (feat/304): секунды как есть, минуты m:ss, часы h:mm:ss
    void etaFormat(void)
    {
        QCOMPARE(SemanticIndexer::formatEta(0), QStringLiteral("0 s"));
        QCOMPARE(SemanticIndexer::formatEta(45000), QStringLiteral("45 s"));
        QCOMPARE(SemanticIndexer::formatEta(59000), QStringLiteral("59 s"));
        QCOMPARE(SemanticIndexer::formatEta(90000), QStringLiteral("1:30"));
        QCOMPARE(SemanticIndexer::formatEta(112000), QStringLiteral("1:52"));
        QCOMPARE(SemanticIndexer::formatEta(3599000), QStringLiteral("59:59"));
        QCOMPARE(SemanticIndexer::formatEta(3723000), QStringLiteral("1:02:03"));
        // Двузначность минут/секунд обязательна: "1:5" не ETA, а баг
        QCOMPARE(SemanticIndexer::formatEta(65000), QStringLiteral("1:05"));
    }

    // Оценка минут (feat/304): 20k чанков при 30 ч/с — ~11 мин;
    // целевая норма "минут на 1000 заметок" считается той же функцией
    void estimateMinutes(void)
    {
        QVERIFY(qAbs(SemanticIndexer::estimateMinutes(20000, 30.0)-11.111)<1e-3);
        // 1000 заметок по 4 чанка при 10 ч/с — 6.7 мин (первый прогон)
        QVERIFY(qAbs(SemanticIndexer::estimateMinutes(4000, 10.0)-6.667)<1e-3);
        // Считать не по чему — честный -1, а не ноль ("мгновенно")
        QCOMPARE(SemanticIndexer::estimateMinutes(1000, 0.0), -1.0);
        QCOMPARE(SemanticIndexer::estimateMinutes(0, 30.0), -1.0);
        QCOMPARE(SemanticIndexer::estimateMinutes(-5, 30.0), -1.0);
    }

    // Дефолт probe-каталога (feat/309): env выше всего, без env
    // и без ai/embed рядом с тест-бинарником — стенд разработчика
    void probeDirEnvWins(void)
    {
        qputenv("SEMSIDE_PROBE", QByteArray("/tmp/fake-probe"));
        const QString got=SemanticSearchEngine::defaultProbeDir();
        qunsetenv("SEMSIDE_PROBE");
        QCOMPARE(got, QStringLiteral("/tmp/fake-probe"));
    }

    void probeDirStandFallback(void)
    {
        qunsetenv("SEMSIDE_PROBE");
        QCOMPARE(SemanticSearchEngine::defaultProbeDir(),
                 QStringLiteral("/media/user/m2data/kasya-probe"));
    }

    // Автостарт векторизации (feat/333): гейт env и поиск пака
    // (бинарь + модель) в SEMSIDE_PROBE. Реальный старт detached-
    // процесса в тест не ходит — проверяем только разрешение
    void embedAutostartGateAndPack(void)
    {
        qunsetenv("SEMSIDE_AUTOSTART");
        QVERIFY(SemanticSearchEngine::embedAutostartEnabled());
        qputenv("SEMSIDE_AUTOSTART", QByteArray("0"));
        QVERIFY(!SemanticSearchEngine::embedAutostartEnabled());
        qputenv("SEMSIDE_AUTOSTART", QByteArray("1"));
        QVERIFY(SemanticSearchEngine::embedAutostartEnabled());
        qunsetenv("SEMSIDE_AUTOSTART");

        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        qputenv("SEMSIDE_PROBE", tmp.path().toUtf8());

        QString binary, model, dir;
        QVERIFY(!SemanticSearchEngine::embedServerLaunchable(&binary, &model, &dir));
        QCOMPARE(dir, tmp.path());

        // Старт без пака — честный отказ с ошибкой, не краш
        QString error;
        QVERIFY(!SemanticSearchEngine::startEmbedServer(
                    QStringLiteral("http://127.0.0.1:8090"), &error));
        QVERIFY(!error.isEmpty());

        auto touch=[&](const QString &name) {
            QFile f(tmp.path()+"/"+name);
            return f.open(QIODevice::WriteOnly);
        };
#ifdef Q_OS_WIN
        QVERIFY(touch(QStringLiteral("llama-server.exe")));
#else
        QVERIFY(touch(QStringLiteral("llama-server")));
#endif
        QVERIFY(touch(QStringLiteral("kasya.gguf")));
        QVERIFY(SemanticSearchEngine::embedServerLaunchable(&binary, &model, &dir));
        QVERIFY(binary.endsWith(
#ifdef Q_OS_WIN
            QStringLiteral("llama-server.exe")
#else
            QStringLiteral("llama-server")
#endif
            ));
        QVERIFY(model.endsWith(QStringLiteral("kasya.gguf")));

        qunsetenv("SEMSIDE_PROBE");
    }

    // Регрессия (Windows-портабл 1.258.16): gigaam-сайдкаров в паке
    // нет (дефолт — только tinyasr), VoiceTranscriptRunner::start()
    // эмитит failed синхронно ДО loop.exec() в runTranscribe, quit()
    // тонул — сборка висела вечно на 0%, до chunk/embed не доходила.
    // Здесь env указывает в никуда: лог обязан показать
    // «Transcription failed, skipped» без cancel и без зависания
    void transcribeMissingSidecarsNoHang(void)
    {
        qputenv("GIGAAM_CHUNKER", QByteArray("/nonexistent/chunk_audio.sh"));
        qputenv("GIGAAM_BIN", QByteArray("/nonexistent/sherpa-onnx-offline"));
        qputenv("GIGAAM_MODEL", QByteArray("/nonexistent/model.int8.onnx"));
        qputenv("GIGAAM_TOKENS", QByteArray("/nonexistent/tokens.txt"));

        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString noteDir=QStringLiteral("notedir1");
        QVERIFY(QDir().mkpath(tmp.path()+"/base/"+noteDir));

        auto writeFile=[&](const QString &path, const QByteArray &data) {
            QFile f(path);
            if(!f.open(QIODevice::WriteOnly))
                return false;
            f.write(data);
            f.close();
            return true;
        };
        QVERIFY(writeFile(tmp.path()+"/mytetra.xml",
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<!DOCTYPE mytetradoc>\n<root><format version=\"1\" subversion=\"2\"/>"
            "<content><node crypt=\"\" id=\"n1\" name=\"B\">"
            "<recordtable><record id=\"r1\" name=\"Rec\" dir=\""+noteDir.toUtf8()+
            "\" file=\"text.html\"/></recordtable></node></content></root>\n"));
        QVERIFY(writeFile(tmp.path()+"/base/"+noteDir+"/text.html",
                          "<html><body>text</body></html>"));
        QVERIFY(writeFile(tmp.path()+"/base/"+noteDir+"/test.wav",
                          QByteArray("RIFFxxxxWAVEfmt ")));

        SemanticIndexer *indexer=new SemanticIndexer();
        indexer->configure(tmp.path(), tmp.path()+"/chunks.sqlite",
                           QStringLiteral("http://127.0.0.1:1"));
        QThread thread;
        indexer->moveToThread(&thread);
        QSignalSpy logSpy(indexer, &SemanticIndexer::logLine);
        QSignalSpy finSpy(indexer, &SemanticIndexer::finished);
        thread.start();
        QVERIFY(QMetaObject::invokeMethod(indexer, "run", Qt::QueuedConnection));

        // Ждем строку пропуска транскрипции (без cancel!)
        bool sawSkip=false;
        QElapsedTimer wait;
        wait.start();
        while(wait.elapsed()<20000 && !sawSkip)
        {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
            for(const QList<QVariant> &args : logSpy)
                if(args.at(0).toString().contains(
                        QStringLiteral("Transcription failed")))
                    sawSkip=true;
        }
        QVERIFY2(sawSkip, "transcribe must skip missing sidecars, not hang");

        indexer->cancel();
        wait.restart();
        while(wait.elapsed()<20000 && finSpy.isEmpty())
            QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
        thread.quit();
        QVERIFY(thread.wait(5000));
        delete indexer;

        qunsetenv("GIGAAM_CHUNKER");
        qunsetenv("GIGAAM_BIN");
        qunsetenv("GIGAAM_MODEL");
        qunsetenv("GIGAAM_TOKENS");
    }
};

QTEST_MAIN(TestSemantic)

#include "test_semantic.moc"

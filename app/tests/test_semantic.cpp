// Математика семантического движка (feat/280): Dense + косинус.
// Чистая логика без сети и индекса: applyDense и cosineScore —
// статики, сайдкар и SQLite в тест не ходят. Паритет с эталоном
// (probe, cos 0.9995 vs sentence-transformers) проверен живьем
// в kasya-probe, здесь — инварианты формулы.
#include <QtTest>
#include <QApplication>
#include <QtMath>

#include "libraries/SemanticSearchEngine.h"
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
};

QTEST_MAIN(TestSemantic)

#include "test_semantic.moc"

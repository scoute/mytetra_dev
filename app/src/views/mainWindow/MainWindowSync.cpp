#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QTextEdit>
#include <QVBoxLayout>

#include "MainWindow.h"
#include "models/appConfig/AppConfig.h"
#include "models/appConfig/AppConfigStorage.h"
#include "models/tree/KnowTreeModel.h"
#include "views/tree/TreeScreen.h"
#include "libraries/GlobalParameters.h"
#include "libraries/ActionLogger.h"
#include "libraries/AppContext.h"
#include "libraries/wyedit/EditorShowTextDispatcher.h"
#include "libraries/sync/SyncClient.h"
#include "libraries/sync/SyncPairFlow.h"
#include "libraries/sync/SyncPairCrypto.h"
#include "libraries/sync/SyncPairing.h"
#include "libraries/sync/SyncHandshake.h"
#include "libraries/sync/SyncIdentity.h"
#include "libraries/sync/SyncNoteIo.h"
#include "libraries/sync/SyncDebug.h"
#include "views/sync/SyncPairDialogs.h"
#include "views/sync/SyncPreviewDialog.h"
#include "views/sync/SyncProgressWindow.h"

extern ActionLogger actionLogger;


// Методы Wi-Fi синка окна (порт с develop-v1-sync, feat/615).
// Сервер/меню/CLI — следующим юнитом (feat/616)


// Headless sync-режим определяется флагами запуска, а не состоянием:
// в нем нет дисплея, поэтому рестор и сейв UI-позиции пропускаются
bool MainWindow::isSyncHeadlessMode(void)
{
    return globalParameters.getSyncHeadlessMode();
}



// Нативный синк уже перечитал модель (save+reload внутри сессии):
// закрываем/обновляем откреплённые окна, которые держали старые Record.
void MainWindow::setNativeSyncBusy(bool busy)
{
    m_nativeSyncBusy=busy;
}


void MainWindow::finishNativeSyncUi(void)
{
    // Heavy-путь обновления окон после перечитывания модели
    // (см. MainWindow::reloadSaveStage): диспетчер через AppContext,
    // закрытие окон удалённых записей — через сигнал-слот
    AppContext::instance().dispatcher()->updateAllWindows();
    emit doUpdateDetachedWindows();
}


QString MainWindow::runSyncToHeadless(const QString &host,
                                      const QString &pin,
                                      quint16 port,
                                      bool &ok,
                                      QString *errorCode,
                                      const QString &scopeRootId,
                                      const SyncPreview::Decisions *silentDecisions,
                                      bool silentPush,
                                      bool silentPull)
{
    SYNC_TRACE_EXTRA(QStringLiteral("host=%1 model=%2 tid=%3")
                     .arg(host, syncPtr(treeScreen->knowTreeModel), syncTid()));
    ok=false;

    if(errorCode!=nullptr)
        errorCode->clear();

    // Снапшот кольца на входе: данные разрешены только если пара
    // с ЭТИМ пиром существовала ДО запуска (гейт 089). Прогон,
    // создавший/починивший пару по PIN, — "попытка установить pair":
    // останавливаемся здесь, данные пойдут следующим запуском.
    // Кольцо: у человека 4-5 устройств, секреты попарные
    const QMap<QString, QString> ringBefore=mytetraConfig.get_syncSecretsRing();
    const QString groupBefore=mytetraConfig.get_syncGroupId();

    SyncClient client(&mytetraConfig);
    client.setTlsMode(static_cast<SyncClient::TlsMode>(
        mytetraConfig.get_syncTlsClientMode()));
    client.setTlsPin(mytetraConfig.get_syncTlsPin(host, port));
    client.setTlsTrustCallback(
        [this](const QString &host, quint16 port, const QSslCertificate &,
               const QString &fingerprint) {
        if(isSyncHeadlessMode())
            return false;

        return SyncPairDialogs::askCertTrust(this, host, port, fingerprint);
    });

    // Предсессионное hello молчало в логах: зависший до сессии клиент
    // не оставлял следов. Дублируем шаги сюда под тем же флагом
    if(syncDebugEnabled())
        qDebug() << "SyncStep: pre-hello" << host << port;

    SyncHelloResult hello=client.hello(host, port);

    if(syncDebugEnabled())
        qDebug() << "SyncStep: pre-hello"
                 << (hello.ok ? QStringLiteral("ok")
                              : QStringLiteral("failed: ")+hello.errorCode);

    // Пара: рабочий секрет уже есть либо input — одноразовый код
    // (16 base32) / легаси-PIN. Общий путь с SyncSession
    const bool codeMode=SyncPairCrypto::isValidCode(
        SyncPairCrypto::normalizeCode(pin));

    // Код генерируется на сервере по pairRequest. GUI-пути уже сделали
    // этот запрос до диалога; headless --sync-to с кодом — нет
    if(codeMode && !hello.remoteDeviceId.isEmpty()
       && SyncIdentity::secretForPeer(&mytetraConfig,
                                      hello.remoteDeviceId).isEmpty())
        client.hello(host, port, true);

    const SyncPairFlow::Result pair=SyncPairFlow::ensurePairing(
        &mytetraConfig, client, host, port, hello, pin);

    if(!pair.ok)
    {
        QString fail=tr("Handshake failed: %1").arg(pair.error);

        if(errorCode!=nullptr)
            *errorCode=pair.errorCode;

        // Подсказки для живых разборок: чьи версии, какой перекос часов,
        // слушает ли другая сторона (Sync now требует слушателя на том конце)
        if(pair.errorCode==QStringLiteral("version-mismatch"))
            fail+=tr(" (theirs: ask peer for --sync-status)");
        else if(pair.errorCode==QStringLiteral("clock-skew"))
            fail+=tr(" (skew %1 ms — compare `date +%%s` on both sides)")
                .arg(hello.skewMs);
        else if(pair.errorCode==QStringLiteral("network"))
            fail+=tr(" (is sync server running on the other side? "
                      "Sync now needs a listener there: Sync menu checkbox "
                      "or --sync-server. For the reverse direction press "
                      "Sync now on that device instead)");

        return fail;
    }

    if(pair.pairedNow && !hello.warning.isEmpty())
        qDebug() << "SyncPair: server warning:" << hello.warning;

    // Пир ответил — запоминаем для окна Sync devices (с IP для Sync now).
    // Адрес уже известного спаренного устройства — только после
    // аутентифицированного hello (fix/428), иначе любой LAN-хост
    // перезаписывал lastIp подменой ответа
    const bool touchAllowed=hello.ok && !hello.remoteDeviceId.isEmpty()
        && hello.remoteDeviceId!=mytetraConfig.get_syncDeviceId()
        && (hello.serverAuthenticated
            || !mytetraConfig.get_syncSecretsRing().contains(hello.remoteDeviceId));

    if(touchAllowed)
        mytetraConfig.touch_syncDevice(hello.remoteDeviceId,
                                       hello.remoteDeviceName,
                                       host, port);

    // Группа: пустая у нас — принимаем удаленную или детерминированную.
    // Чужая непустая при общем PIN — переезд между сетями, хаб прав:
    // берем его группу (зеркало логики SyncSession::run)
    if(!hello.remoteGroupId.isEmpty()
       && hello.remoteGroupId!=mytetraConfig.get_syncGroupId())
    {
        if((mytetraConfig.get_syncGroupId().isEmpty()
            && (hello.serverAuthenticated || !pin.isEmpty()))
           || !pin.isEmpty())
            mytetraConfig.set_syncGroupId(hello.remoteGroupId);
    }
    else if(mytetraConfig.get_syncGroupId().isEmpty()
            && !hello.remoteDeviceId.isEmpty())
    {
        mytetraConfig.set_syncGroupId(
            SyncIdentity::pairGroupId(mytetraConfig.get_syncDeviceId(),
                                      hello.remoteDeviceId));
    }

    // Взаимность: сервер подтверждает пару (answer.paired) — фиксируем.
    // Transition редкий — логируется внутри noteMutual всегда
    if(hello.ok && hello.paired && !hello.remoteDeviceId.isEmpty()
       && hello.remoteDeviceId!=mytetraConfig.get_syncDeviceId())
        SyncHandshake::noteMutual(&mytetraConfig, hello.remoteDeviceId,
                                 "hello answer paired");

    // Пара создана/пересоздана этим запуском — фиксируем и выходим:
    // это была установка пары, данные следующим запуском.
    // (Секрет тут уже гарантированно есть: пустой раньше бы вышел
    // через "Not paired", adopt выше его выставил)
    if(mytetraConfig.get_syncSecretsRing().value(hello.remoteDeviceId)
           !=ringBefore.value(hello.remoteDeviceId)
       || mytetraConfig.get_syncGroupId()!=groupBefore)
    {
        if(errorCode!=nullptr)
            *errorCode=QStringLiteral("pair-established");

        const QString peerName=hello.remoteDeviceName.isEmpty()
            ? hello.remoteDeviceId : hello.remoteDeviceName;

        // Код sync/2: секрет уже подтверждён вторым hello (pending
        // повышен на сервере). Никакого Accept не нужно — только
        // следующий запуск за данными (гейт пары)
        if(codeMode)
        {
            qDebug() << "SyncPair: paired by code with" << peerName
                     << ", next run will transfer data";
            return tr("Paired with %1 by the one-time code. "
                      "Run sync again to transfer data.")
                .arg(peerName);
        }

        // Легаси-PIN: запрос в пару отдельным hello для Accept на сервере
        qDebug() << "SyncPair: sending pair request to"
                 << host << port
                 << "as" << mytetraConfig.get_syncDeviceName()
                 << "(" << mytetraConfig.get_syncDeviceId() << ")";

        const SyncHelloResult offer=client.hello(host, port, true);

        if(syncDebugEnabled())
            qDebug() << "SyncPair: offer answer ok=" << offer.ok
                     << "paired=" << offer.paired
                     << "pairPending=" << offer.pairPending
                     << (offer.warning.isEmpty() ? QString()
                                               : "warning="+offer.warning);

        if(offer.ok && offer.paired)
        {
            qDebug() << "SyncPair: server pre-accepted (standing PIN), "
                        "next run will transfer data";
            return tr("Pair established with %1, "
                      "run sync again to transfer data.")
                .arg(peerName);
        }

        qDebug() << "SyncPair: request sent, waiting for Accept on" << peerName;
        return tr("Pair request sent to %1, "
                  "waiting for Accept on that device. "
                  "Run sync again after accept.")
            .arg(peerName);
    }

    SyncSession session(treeScreen->knowTreeModel,
                        &mytetraConfig,
                        mytetraConfig.storageSection()->get_tetradir());

    // Стратегия первого синка: GUI — диалог, headless — --sync-strategy.
    // Тихий фон (silentDecisions) стратегию не выбирает: она обязана быть
    // улажена заранее (проверяет вызыватель), здесь страховка — Merge
    session.setStrategyResolver(
        [this, silentDecisions](int localItems, int remoteItems) -> SyncStrategy {
            if(silentDecisions!=nullptr)
                return SyncStrategy::Merge;

            if(isSyncHeadlessMode())
            if(isSyncHeadlessMode())
            {
                const QStringList args=QCoreApplication::arguments();
                const int i=args.indexOf(QStringLiteral("--sync-strategy"));

                if(i>=0 && i+1<args.size())
                {
                    const QString value=args.at(i+1);

                    if(value==QStringLiteral("pull"))
                        return SyncStrategy::PullFromHub;

                    if(value==QStringLiteral("push"))
                        return SyncStrategy::PushToHub;

                    if(value==QStringLiteral("merge-by-name"))
                        return SyncStrategy::MergeByName;
                }

                return SyncStrategy::Merge;
            }

            return askSyncStrategy(this, localItems, remoteItems);
        });

    // Предпросмотр синка — только GUI (категории с действиями + diff).
    // Headless: без диалогов, действует guard удалений ниже.
    // Тихий фон: без диалога, готовые тихие решения (только создания
    // в разрешённых направлениях, остальное — Skip до ручного синка)
    if(silentDecisions!=nullptr)
        session.setPreviewResolver(
            [silentDecisions, silentPush, silentPull](
                const SyncPreview::Preview &preview,
                SyncPreview::Decisions &decisions) -> bool {
                decisions=*silentDecisions;

                for(const SyncPreview::Item &item : preview.items)
                {
                    if(item.category!=SyncPreview::Category::Create)
                        continue;

                    if((item.fromLocal && !silentPush)
                       || (!item.fromLocal && !silentPull))
                        decisions.byId[item.id]=SyncPreview::Action::Skip;
                }

                return true;
            });
    else if(!isSyncHeadlessMode())
        session.setPreviewResolver(
            [this, &session, &host, port](
                const SyncPreview::Preview &preview,
                SyncPreview::Decisions &decisions) -> bool {
                return askSyncPreview(
                    preview, decisions, host, port,
                    [&session](const QMap<QString, SyncPreview::Action>
                               &actions) -> bool {
                        return session.syncPartialNow(actions);
                    });
            });

    // Опасный синк (удаления) — явный выбор: продолжить / отменить /
    // восстановиться с сервера. Безопасное едет молча.
    // Headless: диалогов нет, согласие — явный флаг --sync-allow-delete
    session.setDeleteGuard(
        [this](int remoteDeletes, int localDeletes)
            -> SyncSession::DeleteDecision {
            if(isSyncHeadlessMode())
            {
                const QStringList args=QCoreApplication::arguments();

                if(args.contains(QStringLiteral("--sync-allow-delete")))
                    return SyncSession::DeleteDecision::Proceed;

                qWarning() << "Sync: would delete" << remoteDeletes
                           << "item(s) on the other side and" << localDeletes
                           << "locally - refused without --sync-allow-delete";
                return SyncSession::DeleteDecision::Cancel;
            }

            QMessageBox box(this);
            box.setWindowTitle(tr("Sync"));
            box.setIcon(QMessageBox::Warning);
            box.setText(tr("This sync will DELETE data:\n"
                           "%1 item(s) on the other side, "
                           "%2 on this device.\n"
                           "Deleted items go to trash.\n\n"
                           "What to do?")
                        .arg(remoteDeletes).arg(localDeletes));

            QPushButton *continueButton=box.addButton(
                tr("Continue delete"), QMessageBox::YesRole);
            QPushButton *restoreButton=box.addButton(
                tr("Restore from the server instead "
                   "(my data goes to trash)"), QMessageBox::YesRole);
            QPushButton *cancelButton=box.addButton(
                tr("Cancel"), QMessageBox::RejectRole);
            box.setDefaultButton(cancelButton);
            box.exec();

            if(box.clickedButton()==continueButton)
                return SyncSession::DeleteDecision::Proceed;

            if(box.clickedButton()==restoreButton)
                return SyncSession::DeleteDecision::Restore;

            return SyncSession::DeleteDecision::Cancel;
        });

    // PIN пробрасываем и в сессию: ее починка пары — вторая линия обороны
    // (предсессионная выше обычно уже все решила).
    // Перед сессией сохраняем редактируемую запись: иначе текст не уедет
    // на хаб, а скачанная версия перетрет файл (нативный путь не делает
    // reloadSaveStage, в отличие от внешней команды).
    saveTextarea();

    syncDbg(QStringLiteral("gui: BEFORE session.run model=%1 scope=%2")
            .arg(syncPtr(treeScreen->knowTreeModel), scopeRootId));
    SyncReport report;

    // Фон/headless — без окна; интерактив — с прогрессом передачи
    if(isSyncHeadlessMode() || silentDecisions!=nullptr)
    {
        report=session.run(host, port, pin, scopeRootId);
    }
    else
    {
        // Окно прогресса: сессия блокирует GUI, без него окно «умирает»
        SyncProgressWindow progress(session, this);
        report=session.run(host, port, pin, scopeRootId);
    }
    syncDbg(QStringLiteral("gui: AFTER session.run ok=%1 err=%2 model=%3 root=%4")
            .arg(report.ok).arg(report.error)
            .arg(syncPtr(treeScreen->knowTreeModel))
            .arg(syncPtr(treeScreen->knowTreeModel->getRootItemPublic())));

    // Сессия уже сделала save+reload модели. Обновляем/закрываем
    // откреплённые окна, которые держали старые Record (иначе — мёртвые
    // указатели/устаревший текст), как это делает onSyncroCommandFinishWork.
    finishNativeSyncUi();

    // Последний результат по устройству — в окно устройств (и в фон:
    // таймер тоже проходит здесь). Пир известен из предсессионного hello.
    if(hello.ok && !hello.remoteDeviceId.isEmpty())
        mytetraConfig.set_syncDeviceLastResult(
            hello.remoteDeviceId, report.ok,
            report.ok
                ? tr("↑ notes %1, branches %2; ↓ notes %3, branches %4; deletes %5")
                      .arg(report.uploadedNotes).arg(report.uploadedBranches)
                      .arg(report.downloadedNotes).arg(report.downloadedBranches)
                      .arg(report.appliedDeletes)
                : report.error);

    // Headless-прогон: шаги сессии всегда в выводе, иначе зависший клиент
    // молчит и непонятно где встал. GUI показывает только summary
    const QString steps=session.log().join(QStringLiteral("\n"));

    if(!report.ok)
    {
        QString fail=tr("Sync failed: %1").arg(report.error);

        if(errorCode!=nullptr)
            *errorCode=report.errorCode;

        // Поштучные отказы (битый элемент/сервер отверг): без списка
        // пользователь видит только общее "item errors on upload"
        if(!report.errors.isEmpty())
        {
            const int shownCount=qMin(20, report.errors.size());
            QStringList shown=report.errors.mid(0, shownCount);

            if(report.errors.size()>shownCount)
                shown << tr("... and %1 more").arg(report.errors.size()-shownCount);

            fail+=tr("\n\nSkipped items:\n%1").arg(shown.join(QStringLiteral("\n")));
        }

        if(!steps.isEmpty())
            fail+=QStringLiteral("\n-- steps --\n")+steps;

        return fail;
    }

    // Срез по ветке пуст: предпросмотр не открывался (сессия вернулась
    // раньше), вместо сводки — короткий текст для information
    if(report.scopeEmpty)
    {
        ok=true;
        return tr("В этой ветке расхождений нет.");
    }

    QMap<QString, QString> logData;
    logData["upNotes"]=QString::number(report.uploadedNotes);
    logData["downNotes"]=QString::number(report.downloadedNotes);
    logData["upBranches"]=QString::number(report.uploadedBranches);
    logData["downBranches"]=QString::number(report.downloadedBranches);
    logData["appliedDeletes"]=QString::number(report.appliedDeletes);
    logData["conflicts"]=QString::number(report.conflicts.size());
    actionLogger.addAction("syncSession", logData);

    // Успех — короткая сводка. Шаги остаются в session.log()/консоли,
    // в окно их не тащим: сотни "pull branch ..." ничего не объясняют
    ok=true;
    return syncSuccessSummary(report, hello.remoteDeviceName);
}


// Окно предпросмотра синка: категории с действиями, список элементов
// с точечными действиями, diff по требованию. false — отмена
bool MainWindow::askSyncPreview(const SyncPreview::Preview &preview,
                                SyncPreview::Decisions &decisions,
                                const QString &host, quint16 port,
                                const SyncSession::PartialSyncer &partial)
{
    // Чужой текст — pull-note с хаба по требованию, ОДНИМ клиентом
    // на весь диалог: hello один раз подбирает рабочий секрет из кольца
    // и поднимает enc-сессию, дальше все pull-note идут с ним.
    // Голый SyncClient без hello подписывал только легаси-секретом —
    // там, где пара живёт в кольце, хаб отвечал auth-failed и diff
    // показывал «не удалось получить», хотя сам синк (он с hello) шёл
    auto diffClient=std::make_shared<SyncClient>(&mytetraConfig);
    diffClient->setTlsMode(static_cast<SyncClient::TlsMode>(
        mytetraConfig.get_syncTlsClientMode()));
    diffClient->setTlsPin(mytetraConfig.get_syncTlsPin(host, port));
    diffClient->setTlsTrustCallback(
        [this](const QString &tlsHost, quint16 tlsPort, const QSslCertificate &,
               const QString &fingerprint) {
        if(isSyncHeadlessMode())
            return false;

        return SyncPairDialogs::askCertTrust(this, tlsHost, tlsPort, fingerprint);
    });
    const SyncHelloResult diffHello=diffClient->hello(host, port);
    const bool diffAuthed=diffHello.ok;

    if(!diffAuthed)
        qDebug() << "SyncPreview: diff hello failed:"
                 << diffHello.errorCode << diffHello.errorText;

    // Свой текст — из модели; чужой — pull-note с хаба по требованию
    const auto ownText=[this](const SyncPreview::Item &item, bool *ok) -> QString {
        if(ok!=nullptr)
            *ok=false;

        if(item.isBranch)
            return QString();

        const QJsonObject note=SyncNoteIo::serializeNote(
            treeScreen->knowTreeModel, mytetraConfig.storageSection()->get_tetradir(), item.id);

        if(note.contains(QStringLiteral("error")))
            return QString();

        if(ok!=nullptr)
            *ok=true;

        return QString::fromUtf8(QByteArray::fromBase64(
            note.value(QStringLiteral("text")).toString().toLatin1()));
    };

    const auto otherText=[diffClient, diffAuthed, host, port](const SyncPreview::Item &item, bool *ok) -> QString {
        if(ok!=nullptr)
            *ok=false;

        if(item.isBranch)
            return QString();

        // Без hello pull-note всё равно упрётся в auth-failed —
        // не дёргаем сеть вхолостую
        if(!diffAuthed)
            return QString();

        const QJsonObject note=diffClient->pullNote(host, port, item.id);

        // SyncClient на ошибке отдаёт пустой объект (текст ошибки —
        // в lastErrorText), валидная заметка всегда с id
        if(!note.contains(QStringLiteral("id")))
            return QString();

        if(ok!=nullptr)
            *ok=true;

        return QString::fromUtf8(QByteArray::fromBase64(
            note.value(QStringLiteral("text")).toString().toLatin1()));
    };

    // Сохранённые «действия по умолчанию» (если есть) — стартовыми;
    // пункт «Сохранить как умолчание» в меню действий их обновляет.
    SyncPreview::Decisions initial=SyncPreview::Decisions::defaults();
    const QString saved=mytetraConfig.get_syncPreviewActions();

    if(!saved.isEmpty())
        initial=SyncPreview::defaultsFromString(saved);

    SyncPreviewDialog dialog(preview, initial, ownText, otherText, this);
    dialog.setPartialSyncer(partial);
    dialog.setSaveDefaults([this](const SyncPreview::Decisions &d) {
        mytetraConfig.set_syncPreviewActions(
            SyncPreview::serializeDefaults(d));
    });

    if(dialog.exec()!=QDialog::Accepted)
        return false;

    decisions=dialog.decisions();

    return true;
}


// Единое окно отчёта синка: текст можно выделить и скопировать
// (длинные списки ошибок/шагов бесполезны, если их нельзя переслать).
// Шаги (-- steps --) живут за кнопкой «Подробнее» — в свёрнутом виде
// виден только итог. Свой диалог вместо QMessageBox: у того внутренний
// layout при показе затирает выставленный минимум ширины и длинные
// кнопки («Копировать подробности») обрезаются краями
void MainWindow::showSyncReport(QWidget *parent, const QString &title,
                                const QString &text, bool isError)
{
    // Успех без протокольных шагов: это отладочный вывод, а не отчёт
    QString head=text, steps;
    const QString marker=QStringLiteral("\n-- steps --\n");
    const int at=text.indexOf(marker);

    if(at>=0)
    {
        head=text.left(at);
        steps=text.mid(at+marker.size());
    }

    if(!isError)
        steps.clear();

    QDialog dlg(parent);
    dlg.setWindowTitle(title);

    QVBoxLayout *lay=new QVBoxLayout(&dlg);
    QHBoxLayout *top=new QHBoxLayout();
    QLabel *icon=new QLabel();
    icon->setPixmap(dlg.style()->standardIcon(
        isError ? QStyle::SP_MessageBoxWarning
                : QStyle::SP_MessageBoxInformation).pixmap(32, 32));
    top->addWidget(icon, 0, Qt::AlignTop);

    QLabel *summary=new QLabel(head);
    summary->setWordWrap(true);
    summary->setTextInteractionFlags(Qt::TextSelectableByMouse
                                     | Qt::TextSelectableByKeyboard);
    top->addWidget(summary, 1);
    lay->addLayout(top);

    QTextEdit *details=nullptr;

    if(!steps.isEmpty())
    {
        details=new QTextEdit();
        details->setReadOnly(true);
        details->setPlainText(steps);
        details->setMinimumSize(520, 200);
        details->setVisible(false);
        lay->addWidget(details, 1);
    }

    QDialogButtonBox *btns=new QDialogButtonBox(&dlg);
    QPushButton *copy=btns->addButton(tr("Copy details"),
                                      QDialogButtonBox::ActionRole);
    // Копия — без закрытия: подробности могут понадобиться ещё раз
    connect(copy, &QPushButton::clicked, [text]() {
        QApplication::clipboard()->setText(text);
    });

    if(details!=nullptr)
    {
        QPushButton *more=btns->addButton(tr("Details"),
                                          QDialogButtonBox::ActionRole);
        more->setCheckable(true);
        connect(more, &QPushButton::toggled, [&dlg, details](bool on) {
            details->setVisible(on);
            dlg.adjustSize();
        });
    }

    btns->addButton(QDialogButtonBox::Ok);
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(btns);

    dlg.exec();
}


QString MainWindow::syncSuccessSummary(const SyncReport &report,
                                       const QString &peerName)
{
    QString text=peerName.isEmpty()
        ? tr("Synchronization complete.")
        : tr("Synchronization complete with %1.").arg(peerName);

    text+=QStringLiteral("\n\n")
        +tr("Received: %1 branches, %2 notes.\n"
            "Sent: %3 branches, %4 notes.\n"
            "Deleted: %5.")
             .arg(report.downloadedBranches).arg(report.downloadedNotes)
             .arg(report.uploadedBranches).arg(report.uploadedNotes)
             .arg(report.appliedDeletes);

    if(!report.conflicts.isEmpty())
        text+=tr("\n\nConflicts (kept this side, other side in backup):\n%1")
                 .arg(report.conflicts.join(QStringLiteral(", ")));

    if(!report.errors.isEmpty())
        text+=tr("\n\nSkipped items:\n%1")
                 .arg(report.errors.join(QStringLiteral("\n")));

    return text;
}


QString MainWindow::trimSyncReportForDialog(const QString &text)
{
    // Шаги — всё после маркера, ошибки — блок "Item errors" до него
    const QString marker=QStringLiteral("\n-- steps --\n");
    const int at=text.indexOf(marker);
    QString head=text, steps;

    if(at>=0)
    {
        head=text.left(at);
        steps=text.mid(at+marker.size());
    }

    // Ошибки — первые 50, дальше счётчик (их обычно единицы)
    {
        const QStringList lines=head.split(QLatin1Char('\n'));
        int errStart=-1;

        for(int i=0; i<lines.size(); ++i)
            if(lines.at(i).startsWith(QStringLiteral("Item errors")))
            {
                errStart=i+1;
                break;
            }

        if(errStart>=0)
        {
            const int errCount=lines.size()-errStart;

            if(errCount>50)
            {
                QStringList cut=lines.mid(0, errStart+50);
                cut << QStringLiteral("... and %1 more error(s), see full log in console "
                                      "with sync debugging enabled").arg(errCount-50);
                head=cut.join(QLatin1Char('\n'));
            }
        }
    }

    // Шаги: голова+хвост, середину в топку (там push note ×100500).
    // Полный текст остаётся в консоли при включённой отладке синка:
    // каждый шаг туда дублируется через syncDbg
    if(!steps.isEmpty())
    {
        const QStringList lines=steps.split(QLatin1Char('\n'));

        if(lines.size()>60)
        {
            QStringList cut=lines.mid(0, 15);
            cut << QStringLiteral("... [%1 lines omitted — full log in console "
                                  "with sync debugging enabled] ...").arg(lines.size()-55);
            cut+=lines.mid(lines.size()-40);
            steps=cut.join(QLatin1Char('\n'));
        }
    }

    return at>=0 ? head+marker+steps : head;
}


// Диалог стратегии первого синка: данные есть с обеих сторон, пока
// ничего не слилось. Стирание — только в корзину

SyncStrategy MainWindow::askSyncStrategy(QWidget *parent,
                                         int localItems, int remoteItems)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(tr("Sync"));

    QVBoxLayout *layout=new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(
        tr("Both devices already have data.\n"
           "This device: %1 item(s), the other side: %2 item(s).\n\n"
           "How to sync?").arg(localItems).arg(remoteItems), &dialog));

    // Выбор стратегии — радиокнопки: кнопок слишком много,
    // текста в каждой длинный
    QRadioButton *merge=new QRadioButton(
        tr("Merge both trees"), &dialog);
    merge->setToolTip(tr("Both trees stay as they are. "
                         "If the same structure was recreated by hand, "
                         "duplicates are possible."));

    QRadioButton *mergeByName=new QRadioButton(
        tr("Merge same-named branches on the server"), &dialog);
    mergeByName->setToolTip(tr("Branches with equal names are merged into "
                               "the server's branches (server ids win), "
                               "same-named notes stay duplicated, "
                               "then my base becomes the merged result."));

    QRadioButton *pull=new QRadioButton(
        tr("Take from the server"), &dialog);
    pull->setToolTip(tr("My data goes to trash, "
                        "the server's base is downloaded in full."));

    QRadioButton *push=new QRadioButton(
        tr("Replace the server's with mine"), &dialog);
    push->setToolTip(tr("The server's data goes to trash, "
                        "my base is uploaded in full."));

    merge->setChecked(true);

    layout->addWidget(merge);
    layout->addWidget(mergeByName);
    layout->addWidget(pull);
    layout->addWidget(push);

    QDialogButtonBox *buttons=new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted,
            &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected,
            &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    if(dialog.exec()!=QDialog::Accepted)
        return SyncStrategy::Cancel;

    if(mergeByName->isChecked())
        return SyncStrategy::MergeByName;

    if(pull->isChecked())
        return SyncStrategy::PullFromHub;

    if(push->isChecked())
        return SyncStrategy::PushToHub;

    return SyncStrategy::Merge;
}


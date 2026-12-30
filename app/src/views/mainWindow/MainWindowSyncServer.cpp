#include <QAction>
#include <QCursor>
#include <QDateTime>
#include <QHostInfo>
#include <QMenu>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

#include "MainWindow.h"
#include "MenuBuilder.h"
#include "TrayManager.h"
#include "models/appConfig/AppConfig.h"
#include "models/appConfig/AppConfigStorage.h"
#include "models/tree/KnowTreeModel.h"
#include "views/tree/TreeScreen.h"
#include "libraries/GlobalParameters.h"
#include "libraries/ActionLogger.h"
#include "libraries/AppContext.h"
#include "libraries/sync/SyncHub.h"
#include "libraries/sync/SyncIdentity.h"
#include "libraries/sync/SyncPairing.h"
#include "libraries/sync/SyncTls.h"
#include "libraries/sync/SyncHandshake.h"
#include "libraries/sync/SyncNoteIo.h"
#include "libraries/sync/SyncSidecar.h"
#include "libraries/sync/SyncDebug.h"
#include "libraries/SemanticSearchEngine.h"
#include "libraries/wyedit/EditorShowTextDispatcher.h"
#include "views/sync/SyncPairDialogs.h"
#include "views/sync/SyncDevicesDialog.h"

extern ActionLogger actionLogger;


// Сервер, меню-точка входа и таймер нативного синка
// (порт с develop-v1-sync, feat/616)


// Кнопка синхронизации в нативном режиме (см. настройку syncToolbarNative)
void MainWindow::runToolbarNativeSync(bool interactive)
{
    // Нативный синк уже идёт (кнопка модальна, а таймер — нет)
    if(m_nativeSyncBusy)
    {
        qDebug() << "Toolbar native sync: busy, skip";

        // Молчаливый выход здесь выглядел как «кнопка не работает»:
        // периодический тик держит синк минутами, а нажатие уходило
        // только в невидимый qDebug. Единственный собеседник — статусбар
        if(statusBar!=nullptr)
            statusBar->showMessage(
                tr("Background sync is already running, "
                   "the button will work when it finishes"), 10000);

        return;
    }

    m_nativeSyncBusy=true;

    // Сброс флага на любом выходе (меню/отмена/итог): повторный вход
    // таймера или кнопки во время синка пропускается
    struct BusyReset
    {
        MainWindow *w;
        ~BusyReset(void) { w->m_nativeSyncBusy=false; }
    };
    const BusyReset busyReset{this};
    Q_UNUSED(busyReset);
    // Все взаимные пары с известным адресом (как кнопка Sync now
    // в окне устройств: секрет в кольце + lastMutual). Телефоны тоже
    // попадают в список, чтобы меню выбора показывало все устройства,
    // но выбрать их нельзя: входящий синк инициирует телефон
    QList<AppConfig::SyncDeviceInfo> paired;
    QList<AppConfig::SyncDeviceInfo> peers;

    for(const AppConfig::SyncDeviceInfo &info : mytetraConfig.get_syncDevices())
    {
        if(SyncIdentity::secretForPeer(&mytetraConfig, info.id).isEmpty())
            continue;

        if(info.lastMutual<=0)
            continue;

        if(info.lastIp.isEmpty())
            continue;

        paired << info;

        if(info.canServe)
            peers << info;
    }

    if(paired.isEmpty() || peers.isEmpty())
    {
        // Таймер молча пропускает: окно устройств из фона не открываем
        if(!interactive)
        {
            qDebug() << "Toolbar native sync: no pairs, skip (timer)";
            return;
        }

        QMessageBox::information(
            this, tr("Sync"),
            tr("No mutually paired device that accepts incoming sync.\n"
               "A phone must start the sync itself; a desktop hub can be "
               "started here first."));
        onSyncDevices();
        return;
    }

    AppConfig::SyncDeviceInfo target;
    bool haveTarget=false;

    if(paired.size()==1)
    {
        // Пара единственная — окно синка сразу, без лишних кликов
        target=peers.first();
        haveTarget=true;
    }
    else if(!interactive)
    {
        // Таймер: выбирать некому, меню из фона не показываем
        if(peers.size()==1)
        {
            target=peers.first();
            haveTarget=true;
        }
        else
        {
            qDebug() << QStringLiteral("Toolbar native sync: %1 pairs, skip (timer)").arg(paired.size());
            return;
        }
    }
    else
    {
        // Пар несколько — выбираем, с кем синкаться. Рабочие цели
        // (desktop/сервер) сверху, телефоны ниже и погашены: им входящий
        // синк не отправить, но список устройств пользователь видит весь
        QMenu menu(this);

        for(int pass=0; pass<2; ++pass)
            for(const AppConfig::SyncDeviceInfo &info : paired)
            {
                const bool canServe=info.canServe;

                if((pass==0)!=canServe)
                    continue;

                const QString name=info.name.isEmpty() ? info.id : info.name;
                const QString label=canServe
                    ? QStringLiteral("%1 (%2)").arg(name, info.lastIp)
                    : tr("%1 (%2) — phone, start sync there")
                          .arg(name, info.lastIp);
                QAction *act=menu.addAction(label);
                act->setData(info.id);
                act->setEnabled(canServe);
            }

        QAction *picked=menu.exec(QCursor::pos());

        if(picked==nullptr)
            return;

        const QString pickedId=picked->data().toString();

        for(const AppConfig::SyncDeviceInfo &info : peers)
            if(info.id==pickedId)
            {
                target=info;
                haveTarget=true;
                break;
            }

        if(!haveTarget)
            return;
    }

    // Тот же нативный путь, что окно Sync devices: стратегия, окно
    // выбора, итог — всё внутри runSyncToHeadless
    bool ok=false;
    const QString result=runSyncToHeadless(
        target.lastIp, QString(), static_cast<quint16>(target.port), ok);

    showSyncReport(this, ok ? tr("Sync complete") : tr("Sync"),
                   trimSyncReportForDialog(result), !ok);
}


// Фоновый тик таймера в нативе (см. backgroundSyncTick в заголовке)
void MainWindow::backgroundSyncTick(void)
{
    using Category=SyncPreview::Category;
    using Action=SyncPreview::Action;

    // Только натив: внешняя команда идёт старым путём и сюда не попадает
    if(m_nativeSyncBusy)
    {
        qDebug() << "Background sync: busy, skip";
        return;
    }

    // Стратегия не улажена — деструктивный выбор за пользователя не делаем
    if(mytetraConfig.get_syncAskStrategy())
    {
        qDebug() << "Background sync: strategy pending, skip";
        return;
    }

    const bool bgPush=mytetraConfig.get_syncBgPush();
    const bool bgPull=mytetraConfig.get_syncBgPull();

    // Оба направления выкл — фон выключен совсем
    if(!bgPush && !bgPull)
    {
        qDebug() << "Background sync: directions off, skip";
        return;
    }

    // Не чаще раза в 15 минут: полный проход по базе каждый тик
    // диск и сеть грузит, чаще — захлебнётся
    const qint64 now=QDateTime::currentMSecsSinceEpoch();

    if(now-m_bgLastTickMs<15*60*1000)
    {
        qDebug() << "Background sync: too soon, skip";
        return;
    }

    // Те же взаимные пары, что у кнопки (секрет в кольце + lastMutual)
    QList<AppConfig::SyncDeviceInfo> peers;

    for(const AppConfig::SyncDeviceInfo &info : mytetraConfig.get_syncDevices())
    {
        if(SyncIdentity::secretForPeer(&mytetraConfig, info.id).isEmpty())
            continue;

        if(info.lastMutual<=0)
            continue;

        if(info.lastIp.isEmpty())
            continue;

        if(!info.canServe)
            continue;

        peers << info;
    }

    if(peers.isEmpty())
    {
        qDebug() << "Background sync: no pairs, skip";
        return;
    }

    // Round-robin: каждый тик — следующая пара, все по кругу подтянутся
    if(m_bgNextPeer>=peers.size())
        m_bgNextPeer=0;

    const AppConfig::SyncDeviceInfo target=peers.at(m_bgNextPeer);
    m_bgNextPeer++;

    // Тихие решения: едут только создания в разрешённых направлениях,
    // остальное — Skip (дождётся ручного синка с окном). Удаления так
    // не едут вообще: в финальный план не попадают, guard не нужен
    SyncPreview::Decisions silent;
    silent.category[Category::Create]=Action::Apply;
    silent.category[Category::Rename]=Action::Skip;
    silent.category[Category::Edit]=Action::Skip;
    silent.category[Category::MyDelete]=Action::Skip;
    silent.category[Category::TheirDelete]=Action::Skip;

    m_nativeSyncBusy=true;
    m_bgLastTickMs=now;

    // Флаг снимает только деструктор: ранний return между стартом
    // и концом сессии не оставит кнопку мертвой навсегда
    struct BusyReset
    {
        MainWindow *w;
        ~BusyReset(void) { w->m_nativeSyncBusy=false; }
    };
    const BusyReset busyReset{this};
    Q_UNUSED(busyReset);

    // Тихий тик занимает минуты на тяжелой базе и раньше не показывался
    // никак: в это время кнопка молча отбивала нажатия. Сообщаем в
    // статусбар о старте (без таймаута — до замены итоговым текстом)
    if(statusBar!=nullptr)
        statusBar->showMessage(
            tr("Background sync with %1...")
                .arg(target.name.isEmpty() ? target.lastIp : target.name));

    bool ok=false;
    const QString result=runSyncToHeadless(
        target.lastIp, QString(), static_cast<quint16>(target.port), ok,
        nullptr, QString(), &silent, bgPush, bgPull);

    // Итог — только в лог/строку статуса, модалок из фона нет.
    // Ошибку видно в строке состояния и в меню Sync (last sync).
    if(ok)
    {
        qDebug() << "Background sync ok:" << result.left(200);

        if(statusBar!=nullptr)
            statusBar->showMessage(tr("Background sync finished"), 5000);
    }
    else
    {
        qDebug() << "Background sync failed:" << result.left(500);

        if(statusBar!=nullptr)
            statusBar->showMessage(
                tr("Background sync failed: %1").arg(result.left(140)),
                10000);
    }

    refreshSyncStatusUi();
}


// Нативный синк уже перечитал модель (save+reload внутри сессии):


void MainWindow::refreshSyncStatusUi(void)
{
    if(actionSyncMenuBlockPairing!=nullptr)
    {
        const QSignalBlocker block(actionSyncMenuBlockPairing);
        actionSyncMenuBlockPairing->setChecked(
            mytetraConfig.get_syncPairingBlocked());
    }

    if(actionSyncMenuLastRun==nullptr)
        return;

    qint64 newest=0;
    AppConfig::SyncDeviceInfo latest;

    for(const AppConfig::SyncDeviceInfo &info : mytetraConfig.get_syncDevices())
        if(info.lastSync>newest)
        {
            newest=info.lastSync;
            latest=info;
        }

    if(newest<=0)
    {
        actionSyncMenuLastRun->setText(tr("No sync yet"));
        actionSyncMenuLastRun->setToolTip(QString());
        if(trayManager!=nullptr)
            trayManager->setToolTip(tr("MyTetra"));
        return;
    }

    const QString name=latest.name.isEmpty() ? latest.id.left(8) : latest.name;
    const QString text=tr("Last sync: %1 · %2 · %3")
        .arg(QDateTime::fromMSecsSinceEpoch(newest)
                 .toString(QStringLiteral("dd.MM hh:mm")),
             name,
             latest.lastSyncOk ? tr("ok") : tr("error"));

    actionSyncMenuLastRun->setText(text);
    actionSyncMenuLastRun->setToolTip(latest.lastSyncSummary);

    if(trayManager!=nullptr)
        trayManager->setToolTip(tr("MyTetra — %1").arg(text));
}


void MainWindow::onSyncHubDataCommitted(void)
{
    // Headless: дисплея нет, reload позиций/редакторов не нужен
    // (и опасен модальными окнами на шифроветках).
    if(isSyncHeadlessMode())
        return;

    if(treeScreen==nullptr || treeScreen->knowTreeModel==nullptr)
        return;

    reloadSaveStage();
    reloadLoadStage(true);

    AppContext::instance().dispatcher()->updateAllWindows();
    emit doUpdateDetachedWindows();

    statusBar->showMessage(tr("Sync: hub data received, view updated"), 5000);
}


const quint16 MainWindow::syncDefaultPort=47777;


bool MainWindow::startSyncServer(quint16 port, const QString &pairingPin)
{
    m_syncServerError.clear();

    const bool tlsWanted=mytetraConfig.get_syncTlsEnabled();
    const QString tlsCert=tlsWanted
        ? mytetraConfig.get_syncTlsCertPath() : QString();

    if(syncHub!=nullptr && syncHub->isRunning())
    {
        // Уже слушаем другой порт/PIN/TLS (автостарт с 47777 и пустым PIN,
        // затем --sync-server --sync-port/--sync-pair): пересоздаём,
        // иначе headless-спаривание и порт молча игнорируются.
        if(syncHub->port()==port && m_syncHubPin==pairingPin
           && syncHub->tlsEnabled()==tlsWanted && m_syncHubTlsCert==tlsCert)
            return true;

        syncHub->stop();
        delete syncHub;
        syncHub=nullptr;
    }

    if(syncHub==nullptr)
    {
        m_syncHubPin=pairingPin;
        syncHub=new SyncHub(treeScreen->knowTreeModel,
                            &mytetraConfig,
                            SyncSidecar::instance(),
                            mytetraConfig.storageSection()->get_tetradir(),
                            this,
                            pairingPin);

        // Хаб принял пуш с телефона: обновить дерево/записи/редакторы,
        // как в конце клиентского синка. Очередью: коммит уже ответил.
        connect(syncHub, &SyncHub::hubDataCommitted,
                this, &MainWindow::onSyncHubDataCommitted,
                Qt::QueuedConnection);
    }

    // TLS грузим до listen: если сертификат/ключ битые, сервер не
    // поднимается вообще (fail closed), а не откатывается в HTTP
    syncHub->clearTls();
    m_syncHubTlsCert.clear();

    if(tlsWanted)
    {
        QString tlsError;

        if(!syncHub->setTls(mytetraConfig.get_syncTlsCertPath(),
                            mytetraConfig.get_syncTlsKeyPath(), &tlsError))
        {
            m_syncServerError=tlsError;
            qWarning() << "Sync server TLS:" << tlsError;
            return false;
        }

        m_syncHubTlsCert=tlsCert;
    }

    if(!syncHub->start(port))
    {
        m_syncServerError=tr("Cannot listen on port %1: it may be busy.")
            .arg(port);
        return false;
    }

    return true;
}


void MainWindow::stopSyncServer(void)
{
    if(syncHub!=nullptr)
        syncHub->stop();

    // Коды спаривания живут в памяти сервера: остановка их гасит
    SyncPairing::clearAll();
}


bool MainWindow::isSyncServerRunning(void) const
{
    return syncHub!=nullptr && syncHub->isRunning();
}


void MainWindow::onSyncServerToggle(bool checked)
{
    if(checked)
    {
        if(!startSyncServer(syncDefaultPort))
        {
            QMessageBox::warning(this, tr("Sync"),
                                 m_syncServerError.isEmpty()
                                     ? tr("Cannot start sync server.")
                                     : m_syncServerError);
            actionSyncMenuSyncServer->setChecked(false);
            mytetraConfig.set_syncServerAutostart(false);
            return;
        }

        mytetraConfig.set_syncServerAutostart(true);
        actionSyncMenuSyncServer->setToolTip(
            tr("Listening on port %1").arg(syncHub->port()));
        statusBar->showMessage(tr("Sync server started"), 3000);
    }
    else
    {
        stopSyncServer();

        mytetraConfig.set_syncServerAutostart(false);
        actionSyncMenuSyncServer->setToolTip(tr("Not running"));
        statusBar->showMessage(tr("Sync server stopped"), 3000);
    }
}


void MainWindow::onSyncPairing(void)
{
    const QString unknownId=SyncHandshake::lastUnknownDeviceId();
    const QString unknownName=SyncHandshake::lastUnknownDeviceName();

    if(unknownId.isEmpty())
    {
        // Входящих нет — сводка состояния спаривания: кто я, с кем пара,
        // кто стучится. Короткие id (первые 8 символов), полные видно
        // в окне Sync devices
        QString info=tr("This device:\n%1\nFingerprint:\n%2\nGroup: %3")
            .arg(mytetraConfig.get_syncDeviceName(),
                 SyncIdentity::fingerprint(mytetraConfig.get_syncDeviceId()),
                 mytetraConfig.get_syncGroupId());

        const QMap<QString, QString> ring=mytetraConfig.get_syncSecretsRing();
        QStringList pairedLines;

        for(const AppConfig::SyncDeviceInfo &dev : mytetraConfig.get_syncDevices())
        {
            if(dev.id==mytetraConfig.get_syncDeviceId())
                continue;

            if(ring.contains(dev.id))
            {
                const QString label=dev.name.isEmpty() ? dev.id : dev.name;
                pairedLines << QStringLiteral("• %1 (%2…) — %3")
                    .arg(label, dev.id.left(8),
                         dev.lastMutual>0 ? tr("mutual")
                                          : tr("paired, waiting for accept"));
            }
            else if(dev.pairOffer)
            {
                const QString label=dev.name.isEmpty() ? dev.id : dev.name;
                pairedLines << QStringLiteral("• %1 (%2…) — %3")
                    .arg(label, dev.id.left(8), tr("pair requested"));
            }
        }

        if(pairedLines.isEmpty())
            info+=tr("\n\nPaired devices: none");
        else
            info+=tr("\n\nPaired devices (%1):\n%2")
                .arg(pairedLines.size()).arg(pairedLines.join(QStringLiteral("\n")));

        showSyncReport(this, tr("Sync pairing info"), info, false);
        return;
    }

    // Сервер: показать одноразовый код для входящего устройства.
    // PIN на сервере больше не вводится — клиент вводит код у себя
    QString unknownIp;

    for(const AppConfig::SyncDeviceInfo &info : mytetraConfig.get_syncDevices())
        if(info.id==unknownId)
        {
            unknownIp=info.lastIp;
            break;
        }

    QString qrHost=mytetraConfig.get_syncAdvertiseHost();

    if(qrHost.isEmpty())
        qrHost=SyncHandshake::lastLocalAddress();

    if(qrHost.isEmpty())
        qrHost=SyncTls::primaryAddress();

    if(qrHost.isEmpty())
        qrHost=QHostInfo::localHostName();

    QString qrFingerprint=mytetraConfig.get_syncTlsFingerprint();

    if(qrFingerprint.isEmpty()
       && !mytetraConfig.get_syncTlsCertPath().isEmpty())
        qrFingerprint=SyncTls::certificateFingerprint(
            mytetraConfig.get_syncTlsCertPath());

    const quint16 qrPort=syncHub!=nullptr ? syncHub->port() : syncDefaultPort;

    bool rejected=false;
    SyncPairDialogs::showCode(this, unknownId,
                              unknownName.isEmpty() ? unknownId : unknownName,
                              QDateTime::currentMSecsSinceEpoch(),
                              &rejected, unknownIp,
                              mytetraConfig.get_syncPairBindIp(),
                              qrHost, qrPort,
                              mytetraConfig.get_syncTlsEnabled(),
                              qrFingerprint,
                              mytetraConfig.get_syncDeviceName());

    if(rejected)
    {
        mytetraConfig.clear_syncDeviceOffer(unknownId);
        mytetraConfig.clear_syncDevicePendingSecret(unknownId);
    }
}


void MainWindow::onSyncDevices(void)
{
    SyncDevicesDialog dialog(treeScreen->knowTreeModel,
                             &mytetraConfig,
                             mytetraConfig.storageSection()->get_tetradir(),
                             syncHub!=nullptr ? syncHub->port()
                                              : syncDefaultPort,
                             this);
    dialog.exec();

    // Серверный чекбокс мог измениться только из своего пункта меню,
    // устройства — только учет. Синхронизировать нечего
}


// Попап входящего запроса на пару: устройство стучится с pairRequest.
// Принять — общий PIN (та же цепочка, что Accept в окне устройств),
// Отказать — снять запрос, Открыть окна — список устройств
// Запрет новых пар из меню: подтверждение и отмена незавершённых пар
void MainWindow::onSyncBlockPairingToggled(bool checked)
{
    if(checked)
    {
        if(QMessageBox::question(
               this, tr("Sync"),
               tr("Block new pairings?\n\n"
                  "Existing devices keep syncing. Any pairing in progress "
                  "will be cancelled (codes and pending secrets)."))
           !=QMessageBox::Yes)
        {
            const QSignalBlocker block(actionSyncMenuBlockPairing);
            actionSyncMenuBlockPairing->setChecked(false);
            return;
        }

        SyncPairing::clearAll();

        for(const AppConfig::SyncDeviceInfo &info : mytetraConfig.get_syncDevices())
            mytetraConfig.clear_syncDevicePendingSecret(info.id);
    }

    mytetraConfig.set_syncPairingBlocked(checked);
}


void MainWindow::onSyncPairRequest(const QString &deviceId, const QString &deviceName)
{
    // Headless: показывать некому, запрос и так виден в окне устройств
    if(isSyncHeadlessMode() || syncPairPopupActive)
        return;

    // Показываем отложенно: сигнал прилетает из обработчика hello сервера,
    // модальный диалог прямо там заблокировал бы отправку ответа клиенту
    // (тот висел бы до нажатия кнопки и упал бы по таймауту)
    QTimer::singleShot(0, this, [this, deviceId, deviceName]() {
        if(syncPairPopupActive)
            return;

        syncPairPopupActive=true;
        QString shownName=deviceName.isEmpty() ? deviceId : deviceName;
        QString peerIp;

        // IP помогает отличить «то самое» устройство в списке
        for(const AppConfig::SyncDeviceInfo &info : mytetraConfig.get_syncDevices())
            if(info.id==deviceId && !info.lastIp.isEmpty())
            {
                peerIp=info.lastIp;
                shownName+=QStringLiteral(" (%1)").arg(info.lastIp);
                break;
            }

        // Код показываем на сервере; клиент вводит его у себя.
        // Код живёт 5 минут и одноразовый — PIN на сервере больше не вводим
        QString qrHost=mytetraConfig.get_syncAdvertiseHost();

        if(qrHost.isEmpty())
            qrHost=SyncHandshake::lastLocalAddress();

        if(qrHost.isEmpty())
            qrHost=SyncTls::primaryAddress();

        if(qrHost.isEmpty())
            qrHost=QHostInfo::localHostName();

        QString qrFingerprint=mytetraConfig.get_syncTlsFingerprint();

        if(qrFingerprint.isEmpty()
           && !mytetraConfig.get_syncTlsCertPath().isEmpty())
            qrFingerprint=SyncTls::certificateFingerprint(
                mytetraConfig.get_syncTlsCertPath());

        const quint16 qrPort=syncHub!=nullptr ? syncHub->port()
                                              : syncDefaultPort;

        bool rejected=false;
        SyncPairDialogs::showCode(this, deviceId, shownName,
                                  QDateTime::currentMSecsSinceEpoch(),
                                  &rejected, peerIp,
                                  mytetraConfig.get_syncPairBindIp(),
                                  qrHost, qrPort,
                                  mytetraConfig.get_syncTlsEnabled(),
                                  qrFingerprint,
                                  mytetraConfig.get_syncDeviceName());

        if(rejected)
        {
            mytetraConfig.clear_syncDeviceOffer(deviceId);
            mytetraConfig.clear_syncDevicePendingSecret(deviceId);
            statusBar->showMessage(tr("Pair request from %1 rejected")
                                   .arg(shownName), 5000);
        }
        else
        {
            statusBar->showMessage(
                tr("Code shown for %1; enter it on that device")
                    .arg(shownName), 8000);
        }

        syncPairPopupActive=false;
    });
}


// Автостарт llama-server векторизации (feat/333): асинхронная
// проверка /health; сервер поднят вручную (или остался от
// прошлого запуска) — ничего не делаем, пак на месте и сервер
// мертв — стартуем detached (Windows: отдельное окно терминала,
// где виден лог llama.cpp). Тихо пропускаем все «нельзя»:
// нет пака — семантика просто недоступна, как до этой фичи
void MainWindow::maybeStartEmbedServer(void)
{
    if(!SemanticSearchEngine::embedAutostartEnabled())
        return;
    if(!SemanticSearchEngine::embedServerLaunchable())
        return;

    const QString url=SemanticSearchEngine::defaultServerUrl();
    QNetworkAccessManager *net=new QNetworkAccessManager(this);
    QNetworkReply *reply=net->get(QNetworkRequest(QUrl(url+QStringLiteral("/health"))));
    connect(reply, &QNetworkReply::finished, this, [this, net, reply, url]() {
        const bool online=(reply->error()==QNetworkReply::NoError);
        reply->deleteLater();
        net->deleteLater();
        if(online)
            return;

        QString error;
        if(SemanticSearchEngine::startEmbedServer(url, &error))
            qDebug() << "embed autostart: llama-server launching from"
                     << SemanticSearchEngine::defaultProbeDir();
        else
            qDebug() << "embed autostart failed:" << error;
    });
}

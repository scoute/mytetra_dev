#include <QJsonArray>

#include "SyncHub.h"
#include "SyncServer.h"
#include "SyncHandshake.h"
#include "SyncManifest.h"
#include "SyncSidecar.h"
#include "SyncNoteIo.h"
#include "SyncDebug.h"
#include "SyncDataCrypto.h"
#include "models/tree/KnowTreeModel.h"
#include "models/appConfig/AppConfig.h"

#include <QElapsedTimer>
#include <QDateTime>
#include <QMetaObject>

#include <QDebug>


namespace
{
int g_localSessions=0;
}

SyncHubBusyGuard::SyncHubBusyGuard(void)
{
    ++g_localSessions;
}

SyncHubBusyGuard::~SyncHubBusyGuard(void)
{
    if(g_localSessions>0)
        --g_localSessions;
}

bool SyncHub::localSessionActive(void)
{
    return g_localSessions>0;
}


bool SyncHub::dataAllowed(void) const
{    SYNC_TRACE();

    // Кольцо: данные разрешены при хоть одной паре (4-5 устройств),
    // привязка к конкретному пиру больше не требуется
    return config!=nullptr && config->hasSyncPairing();
}


struct PreparedData
{
    bool ok=false;
    bool encrypted=false;
    SyncDataCrypto::Context ctx;
    QJsonObject body;
    QJsonObject error;
};


static QJsonObject notPairedAnswer(void)
{    SYNC_TRACE();

    QJsonObject answer;
    answer[QStringLiteral("error")]=QStringLiteral("not-paired");
    return answer;
}


// Проверка proof пары на data-маршруте. Пустая строка — ок,
// иначе текст ошибки для поля error (auth-failed)
static QString checkAuth(AppConfig *config, const QString &route,
                         const QJsonObject &request)
{    SYNC_TRACE();

    QString detail;

    if(!SyncHandshake::checkDataAuth(config, route, request,
                                     QDateTime::currentMSecsSinceEpoch(),
                                     detail))
    {
        const QString error=detail.isEmpty() ? QStringLiteral("auth failed")
                                             : detail;
        syncDbg("hub: "+route+" rejected: "+error);
        return error;
    }

    return QString();
}


static QJsonObject authFailedAnswer(const QString &detail)
{
    QJsonObject answer;
    answer[QStringLiteral("error")]=QStringLiteral("auth-failed");
    answer[QStringLiteral("detail")]=detail;
    return answer;
}


SyncHub::SyncHub(KnowTreeModel *model, AppConfig *config,
                 SyncSidecar &sidecar, const QString &tetradir,
                 QObject *parent, const QString &pairingPin)
    : QObject(parent),
      model(model),
      config(config),
      sidecar(&sidecar),
      tetradir(tetradir)
{    SYNC_TRACE_EXTRA(QStringLiteral("model=%1").arg(syncPtr(model)));

    server=new SyncServer(this);
    SyncHandshake::registerRoutes(server, this->config, pairingPin);

    // LAN-discovery: отвечаем на пробы скана своей идентичностью
    server->setDiscoveryIdentity([config]() -> QJsonObject {
        QJsonObject identity;
        identity[QStringLiteral("deviceId")]=config->get_syncDeviceId();
        identity[QStringLiteral("deviceName")]=config->get_syncDeviceName();
        return identity;
    });

    // Общий вход data-маршрута: либо старый HMAC-proof (plain), либо
    // enc-конверт (AEAD ключом пары). На выходе — либо ответ как есть,
    // либо зашифрованный тем же ключом
    auto prepare=[this](const QString &route,
                        const QJsonObject &request) -> PreparedData {
        PreparedData p;

        if(!this->dataAllowed())
        {
            p.error=notPairedAnswer();
            return p;
        }

        // Идет локальный синк в этом же процессе (fix/429): входящий
        // data-запрос применялся бы в модель посреди сессии/диалога
        // предпросмотра (тот же event loop, вложенные exec())
        if(localSessionActive())
        {
            QJsonObject busy;
            busy[QStringLiteral("error")]=QStringLiteral("busy");
            busy[QStringLiteral("detail")]=
                QStringLiteral("local sync session in progress, retry later");
            p.error=busy;
            return p;
        }

        if(request.contains(QStringLiteral("_enc")))
        {
            QString error;

            if(!SyncDataCrypto::openRequest(
                   this->config, this->config->get_syncDeviceId(), route,
                   request,
                   QDateTime::currentMSecsSinceEpoch(),
                   p.body, p.ctx, error))
            {
                p.error=authFailedAnswer(error);
                return p;
            }

            p.encrypted=true;
            encOnlyDevices.insert(p.ctx.clientId);
        }
        else if(encOnlyDevices.contains(request.value(QStringLiteral("_dev")).toString())
                || this->config->get_syncDeviceEnc(
                       request.value(QStringLiteral("_dev")).toString()))
        {
            // Липкий enc переживает рестарт хаба (fix/397): раньше
            // encOnlyDevices жил только в памяти до первого enc-запроса
            p.error=authFailedAnswer(QStringLiteral("enc required for this device"));
            return p;
        }
        else
        {
            const QString authErr=checkAuth(this->config, route, request);

            if(!authErr.isEmpty())
            {
                p.error=authFailedAnswer(authErr);
                return p;
            }

            p.body=request;
        }

        p.ok=true;
        return p;
    };

    auto finish=[this](const PreparedData &p,
                       const QJsonObject &answer) -> QJsonObject {
        if(p.encrypted)
            return SyncDataCrypto::sealResponse(p.ctx, answer);

        return answer;
    };

    // Компактное дерево для инкрементального плана: все ветки с хешами,
    // но заметки — только для веток, чей directHash не совпал с клиентом
    server->addRoute(QStringLiteral("POST /tree"),
                     [this, prepare, finish](const QJsonObject &request) -> QJsonObject {
        const PreparedData p=prepare(QStringLiteral("POST /tree"), request);
        if(!p.ok)
            return p.error;

        const SyncManifest full=
            SyncManifestBuilder::build(this->model, *this->sidecar,
                                       this->tetradir);
        const QJsonObject clientHashes=
            p.body.value(QStringLiteral("directHashes")).toObject();

        // Кап запроса (fix/432): каждый ключ — обход модели, огромный
        // объект на один запрос вешал хаб до ответа
        if(clientHashes.size()>5000)
        {
            QJsonObject err;
            err[QStringLiteral("error")]=QStringLiteral("bad-request");
            err[QStringLiteral("detail")]=QStringLiteral("too many directHashes");
            return err;
        }

        SyncManifest partial;
        partial.branches=full.branches;
        partial.tombstones=full.tombstones;
        partial.rootHash=full.rootHash;

        QMap<QString, QStringList> noteIdsByBranch;

        for(auto nit=full.notes.constBegin(); nit!=full.notes.constEnd(); ++nit)
            noteIdsByBranch[nit.value().branchId] << nit.key();

        for(auto it=full.branches.constBegin();
            it!=full.branches.constEnd(); ++it)
        {
            const QString clientHash=
                clientHashes.value(it.key()).toString();
            const bool changed=clientHash.isEmpty()
                || clientHash!=it.value().directHash;

            if(!changed)
                continue;

            for(const QString &noteId : noteIdsByBranch.value(it.key()))
                partial.notes.insert(noteId, full.notes.value(noteId));
        }

        return finish(p, partial.toJson());
    });

    // Манифест локальной базы для спока
    server->addRoute(QStringLiteral("POST /manifest"),
                     [this, prepare, finish](const QJsonObject &request) -> QJsonObject {
        const PreparedData p=prepare(QStringLiteral("POST /manifest"), request);
        if(!p.ok)
            return p.error;

        QString scope=p.body.value(QStringLiteral("scope")).toString();

        if(scope==QStringLiteral("0"))
            scope.clear();

        QElapsedTimer mt; mt.start();
        const SyncManifest manifest=
            SyncManifestBuilder::build(this->model, *this->sidecar,
                                       this->tetradir, scope);
        const qint64 buildMs=mt.restart();
        QJsonObject mjson=manifest.toJson();

        // Эхо scope: клиент понимает, что старый сервер поле ignored
        // и нужно строить полный локальный манифест/резать план
        if(!scope.isEmpty())
            mjson[QStringLiteral("scope")]=scope;

        qDebug() << "SyncHub: manifest built notes="
                 << manifest.notes.size() << "branches="
                 << manifest.branches.size() << "tombs="
                 << manifest.tombstones.size() << "scope=" << scope
                 << "in" << buildMs
                 << "ms + toJson" << mt.elapsed() << "ms";
        return finish(p, mjson);
    });

    // Отложенный синк ветки: хаб отдаёт задание конкретному
    // аутентифицированному устройству при его следующем sync
    server->addRoute(QStringLiteral("POST /pending-scope"),
                     [this, config, prepare, finish](const QJsonObject &request) -> QJsonObject {
        const PreparedData p=prepare(QStringLiteral("POST /pending-scope"), request);
        if(!p.ok)
            return p.error;

        const QString clientId=p.encrypted
            ? p.ctx.clientId
            : p.body.value(QStringLiteral("_dev")).toString();

        QString branch;
        QString name;
        QString task;

        QJsonObject answer;

        if(config->get_syncDevicePendingScope(clientId, &branch, &name, &task))
        {
            QJsonObject scope;
            scope[QStringLiteral("id")]=task;
            scope[QStringLiteral("branch")]=branch;
            scope[QStringLiteral("name")]=name;
            answer[QStringLiteral("scope")]=scope;

            // Задание одноразовое: отдаём и сразу снимаем. Иначе при
            // неудачном /clear-scope телефон каждый раз сначала качал
            // ту же ветку, а потом запускал обычный синк
            config->clear_syncDevicePendingScope(clientId, task);
        }

        return finish(p, answer);
    });

    // Подтверждение задания: устройство выполнило скоуп-синк
    server->addRoute(QStringLiteral("POST /clear-scope"),
                     [this, config, prepare, finish](const QJsonObject &request) -> QJsonObject {
        const PreparedData p=prepare(QStringLiteral("POST /clear-scope"), request);
        if(!p.ok)
            return p.error;

        const QString clientId=p.encrypted
            ? p.ctx.clientId
            : p.body.value(QStringLiteral("_dev")).toString();
        const QString task=p.body.value(QStringLiteral("id")).toString();

        config->clear_syncDevicePendingScope(clientId, task);

        QJsonObject answer;
        answer[QStringLiteral("ok")]=true;
        return finish(p, answer);
    });

    // Заметка целиком: поля, блоб текста как лежит, аттачи байтами.
    // Шифрованные отдаются шифртекстом, ключ не нужен и не отдается
    server->addRoute(QStringLiteral("POST /pull-note"),
                     [this, prepare, finish](const QJsonObject &request) -> QJsonObject {
        const PreparedData p=prepare(QStringLiteral("POST /pull-note"), request);
        if(!p.ok)
            return p.error;

        return finish(p, pullNote(
            p.body.value(QStringLiteral("id")).toString(),
            p.body.value(QStringLiteral("branch")).toString()));
    });

    // Пакет заметок: один HTTP-запрос на десятки записей. Без этого
    // каждая заметка — отдельный round-trip, и синк тысяч файлов
    // упирается в протокол, а не в сеть/диск
    server->addRoute(QStringLiteral("POST /pull-notes"),
                     [this, prepare, finish](const QJsonObject &request) -> QJsonObject {
        const PreparedData p=prepare(QStringLiteral("POST /pull-notes"), request);
        if(!p.ok)
            return p.error;

        const QJsonArray items=p.body.value(QStringLiteral("items")).toArray();
        QJsonArray notes;

        if(items.size()>1000)
        {
            QJsonObject err;
            err[QStringLiteral("error")]=QStringLiteral("bad-request");
            err[QStringLiteral("detail")]=QStringLiteral("too many items");
            return err;
        }

        for(const QJsonValue &value : items)
        {
            const QJsonObject item=value.toObject();
            const QString id=item.value(QStringLiteral("id")).toString();
            QJsonObject note=pullNote(
                id, item.value(QStringLiteral("branch")).toString());

            // Для сопоставления на клиенте ошибка тоже несёт id
            if(!note.contains(QStringLiteral("id")))
                note[QStringLiteral("id")]=id;

            notes.append(note);
        }

        QJsonObject answer;
        answer[QStringLiteral("notes")]=notes;
        return finish(p, answer);
    });

    // Пакет веток: мобилка качает сотни веток, по одной это снова
    // десятки секунд на Wi-Fi
    server->addRoute(QStringLiteral("POST /pull-branches"),
                     [this, prepare, finish](const QJsonObject &request) -> QJsonObject {
        const PreparedData p=prepare(QStringLiteral("POST /pull-branches"), request);
        if(!p.ok)
            return p.error;

        const QJsonArray items=p.body.value(QStringLiteral("items")).toArray();
        QJsonArray branches;

        if(items.size()>1000)
        {
            QJsonObject err;
            err[QStringLiteral("error")]=QStringLiteral("bad-request");
            err[QStringLiteral("detail")]=QStringLiteral("too many items");
            return err;
        }

        for(const QJsonValue &value : items)
        {
            const QString id=value.toObject()
                .value(QStringLiteral("id")).toString();
            QJsonObject branch=pullBranch(id);

            if(!branch.contains(QStringLiteral("id")))
                branch[QStringLiteral("id")]=id;

            branches.append(branch);
        }

        QJsonObject answer;
        answer[QStringLiteral("branches")]=branches;
        return finish(p, answer);
    });

    // Ветка целиком: поля + parentId
    server->addRoute(QStringLiteral("POST /pull-branch"),
                     [this, prepare, finish](const QJsonObject &request) -> QJsonObject {
        const PreparedData p=prepare(QStringLiteral("POST /pull-branch"), request);
        if(!p.ok)
            return p.error;

        return finish(p, pullBranch(p.body.value(QStringLiteral("id")).toString()));
    });

    // Прием заметки целиком (создание или обновление, id сохраняются).
    // Ветка должна уже существовать: клиент шлет ветки раньше заметок
    server->addRoute(QStringLiteral("POST /push-note"),
                     [this, prepare, finish](const QJsonObject &request) -> QJsonObject {
        const PreparedData p=prepare(QStringLiteral("POST /push-note"), request);
        if(!p.ok)
            return p.error;

        return finish(p, applyNote(p.body));
    });
    // Прием ветки целиком (создание или обновление полей, id сохраняется)
    server->addRoute(QStringLiteral("POST /push-branch"),
                     [this, prepare, finish](const QJsonObject &request) -> QJsonObject {
        const PreparedData p=prepare(QStringLiteral("POST /push-branch"), request);
        if(!p.ok)
            return p.error;

        return finish(p, applyBranch(p.body));
    });

    // Применить удаление по tombstone: ветка с поддеревом или заметка.
    // Время tombstone'а — удаленное, не локальное (иначе пинг-понг)
    server->addRoute(QStringLiteral("POST /push-delete"),
                     [this, prepare, finish](const QJsonObject &request) -> QJsonObject {
        const PreparedData p=prepare(QStringLiteral("POST /push-delete"), request);
        if(!p.ok)
            return p.error;

        return finish(p, applyDelete(
            p.body.value(QStringLiteral("id")).toString(),
            p.body.value(QStringLiteral("deletedAt")).toVariant().toLongLong()));
    });

    // Фиксация сессии: сейв базы и перезагрузка моделей,
    // чтобы виды показали примененное. Вызывает клиент в конце плана
    server->addRoute(QStringLiteral("POST /commit"),
                     [this, prepare, finish](const QJsonObject &request) -> QJsonObject {
        const PreparedData p=prepare(QStringLiteral("POST /commit"), request);
        if(!p.ok)
            return p.error;

        syncDbg(QStringLiteral("hub: BEFORE save model=%1 tid=%2")
                .arg(syncPtr(this->model), syncTid()));
        QElapsedTimer saveTimer;
        saveTimer.start();
        this->model->save();

        // Компакция сайдкара (fix/330): за сессию журнал мог собрать
        // тысячи строк (массовые удаления/приемы). Поглощаем одной
        // полной записью — это и итоговая durability для надгробий
        SyncSidecar::instance().save();

        // Reload после save был лишним: модель уже содержит все принятые
        // изменения, а полный разбор 7k-заметок на каждом commit — это
        // секунды ожидания у клиента. Указатели и данные в памяти свежие.
        syncDbg(QStringLiteral("hub: commit saved in %1 ms")
                .arg(saveTimer.elapsed()));

        // Виды не следят за apply-приёмом: сообщаем GUI, что база
        // изменилась. Очередью — сначала уходит ответ клиенту,
        // тяжёлый reload дерева уже после (клиент не ждёт секунды).
        QMetaObject::invokeMethod(this, "hubDataCommitted",
                                   Qt::QueuedConnection);

        QJsonObject answer;
        answer[QStringLiteral("ok")]=true;
        return finish(p, answer);
    });

    // Полная замена содержимого хаба (стратегия "заменить серверные
    // моими"): база уходит в корзину без tombstone'ов, журнал стирается.
    // Дальше клиент заливает свое. Только для стратегий первого синка!
    server->addRoute(QStringLiteral("POST /reset"),
                     [this, prepare, finish](const QJsonObject &request) -> QJsonObject {
        const PreparedData p=prepare(QStringLiteral("POST /reset"), request);
        if(!p.ok)
            return p.error;

        syncDbg(QStringLiteral("hub: reset BEFORE wipe model=%1")
                .arg(syncPtr(this->model)));
        const QString error=SyncNoteIo::wipeAll(this->model);
        syncDbg(QStringLiteral("hub: reset AFTER wipe err=%1").arg(error));

        QJsonObject answer;

        if(!error.isEmpty())
            answer[QStringLiteral("error")]=error;
        else
            answer[QStringLiteral("ok")]=true;

        return finish(p, answer);
    });

    // Слияние веток по именам (стратегия "объединение"): клиент шлет id
    // своих веток, хаб вливает их в одноименные свои (id хаба побеждает)
    server->addRoute(QStringLiteral("POST /merge-by-name"),
                     [this, prepare, finish](const QJsonObject &request) -> QJsonObject {
        const PreparedData p=prepare(QStringLiteral("POST /merge-by-name"), request);
        if(!p.ok)
            return p.error;

        QStringList ids;
        const QJsonArray arr=p.body.value(QStringLiteral("branchIds")).toArray();

        for(const QJsonValue &value : arr)
            ids << value.toString();

        syncDbg(QStringLiteral("hub: merge-by-name BEFORE model=%1 n=%2")
                .arg(syncPtr(this->model)).arg(ids.size()));
        QJsonObject answer;
        const QString error=SyncNoteIo::mergeByName(this->model, ids);

        if(!error.isEmpty())
            answer[QStringLiteral("error")]=error;
        else
            answer[QStringLiteral("ok")]=true;

        return finish(p, answer);
    });
}


SyncHub::~SyncHub(void)
{    SYNC_TRACE();

    stop();
}


bool SyncHub::start(quint16 port)
{    SYNC_TRACE();

    return server->start(port);
}


bool SyncHub::setTls(const QString &certPath, const QString &keyPath,
                     QString *error)
{
    return server->setTls(certPath, keyPath, error);
}


void SyncHub::clearTls(void)
{
    server->clearTls();
}


bool SyncHub::tlsEnabled(void) const
{
    return server->tlsEnabled();
}


QString SyncHub::tlsFingerprint(void) const
{
    return server->tlsFingerprint();
}


void SyncHub::stop(void)
{    SYNC_TRACE();

    server->stop();
}


bool SyncHub::isRunning(void) const
{
    return server->isRunning();
}


quint16 SyncHub::port(void) const
{
    return server->port();
}


void SyncHub::setHub(bool hub)
{
    this->hub=hub;
}


bool SyncHub::isHub(void) const
{
    return hub;
}


QJsonObject SyncHub::pullNote(const QString &id, const QString &branchId)
{    SYNC_TRACE_EXTRA(QStringLiteral("id=%1").arg(id));

    return SyncNoteIo::serializeNote(model, tetradir, id, branchId);
}


QJsonObject SyncHub::pullBranch(const QString &id)
{    SYNC_TRACE_EXTRA(QStringLiteral("id=%1").arg(id));

    return SyncNoteIo::serializeBranch(model, id);
}


QJsonObject SyncHub::applyNote(const QJsonObject &request)
{    SYNC_TRACE();

    const QString id=request.value(QStringLiteral("id")).toString();
    const QString error=SyncNoteIo::applyNote(model, tetradir, request);

    if(error.isEmpty())
        syncDbg("hub: push-note "+id+" applied");
    else
        syncDbg("hub: push-note "+id+" rejected: "+error);

    QJsonObject answer;

    if(!error.isEmpty())
        answer[QStringLiteral("error")]=error;
    else
        answer[QStringLiteral("ok")]=true;

    return answer;
}


QJsonObject SyncHub::applyBranch(const QJsonObject &request)
{    SYNC_TRACE();

    const QString id=request.value(QStringLiteral("id")).toString();
    const QString error=SyncNoteIo::applyBranch(model, request);

    if(error.isEmpty())
        syncDbg("hub: push-branch "+id+" applied");
    else
        syncDbg("hub: push-branch "+id+" rejected: "+error);

    QJsonObject answer;

    if(!error.isEmpty())
        answer[QStringLiteral("error")]=error;
    else
        answer[QStringLiteral("ok")]=true;

    return answer;
}


QJsonObject SyncHub::applyDelete(const QString &id, qint64 deletedAt)
{    SYNC_TRACE_EXTRA(QStringLiteral("id=%1").arg(id));

    const QString error=SyncNoteIo::applyDelete(model, id, deletedAt);

    if(error.isEmpty())
        syncDbg("hub: push-delete "+id+" applied");
    else
        syncDbg("hub: push-delete "+id+" rejected: "+error);

    QJsonObject answer;

    if(!error.isEmpty())
        answer[QStringLiteral("error")]=error;
    else
        answer[QStringLiteral("ok")]=true;

    return answer;
}

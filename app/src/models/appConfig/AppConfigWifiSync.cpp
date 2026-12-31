#include <QUuid>
#include <QRandomGenerator>
#include <QHostInfo>
#include <QDateTime>

#include "AppConfig.h"


// Идентификатор устройства для синхронизации. Генерируется один раз
// при первом обращении (32 случайных байта hex) и хранится в конфиге
// Пригодность id устройства для хранения в QSettings-группах
// syncDevices/<id>/... (fix/410): hello неаутентифицирован, а id
// вида "a/1" создавал вложенные группы и обходил кап в 64
// устройства в touch_syncDevice, раздувая conf.ini без предела
static bool isStorableSyncDeviceId(const QString &id)
{
    if(id.isEmpty() || id.size()>128)
        return false;

    for(const QChar c : id)
    {
        if(c==QLatin1Char('/') || c==QLatin1Char('\\')
           || c==QLatin1Char('%') || c==QLatin1Char('[')
           || c==QLatin1Char(']') || c.category()==QChar::Other_Control)
            return false;
    }

    return true;
}


QString AppConfig::get_syncDeviceId(void)
{
    QString id=m_conf->value("syncDeviceId", QString()).toString();

    if(!id.isEmpty())
        return id;

    QByteArray bytes;
    bytes.reserve(32);
    for(int i=0; i<32; ++i)
        bytes.append(static_cast<char>(QRandomGenerator::global()->generate() & 0xFF));

    id=QString::fromLatin1(bytes.toHex());
    m_conf->setValue("syncDeviceId", id);

    return id;
}


// Имя устройства для показа при спаривании. По умолчанию имя хоста
QString AppConfig::get_syncDeviceName(void)
{
    QString name=m_conf->value("syncDeviceName", QString()).toString();

    if(!name.isEmpty())
        return name;

    name=QHostInfo::localHostName();
    m_conf->setValue("syncDeviceName", name);

    return name;
}


bool AppConfig::set_syncDeviceName(const QString &name)
{
    m_conf->setValue("syncDeviceName", name);
    return true;
}


// Группа sync-сети. Пусто = устройство нигде не состоит (девственно чистое)
QString AppConfig::get_syncGroupId(void)
{
    return m_conf->value("syncGroupId", QString()).toString();
}


bool AppConfig::set_syncGroupId(const QString &groupId)
{
    m_conf->setValue("syncGroupId", groupId);
    return true;
}


QString AppConfig::get_syncPairingSecret(void) const
{
    return m_conf->value("syncPairingSecret", QString()).toString();
}


bool AppConfig::set_syncPairingSecret(const QString &secret)
{
    m_conf->setValue("syncPairingSecret", secret);
    return true;
}


// Устройство, с которым выведен текущий секрет.
// Нужно окну Sync devices: галочка "спарено" только у своей пары
QString AppConfig::get_syncPairedDeviceId(void) const
{
    return m_conf->value("syncPairedDeviceId", QString()).toString();
}


bool AppConfig::set_syncPairedDeviceId(const QString &deviceId)
{
    m_conf->setValue("syncPairedDeviceId", deviceId);
    return true;
}

// Секрет пары с конкретным устройством (кольцо личного облака).
// Пустой id или секрет не пишем: тихий игнор вместо порчи чужой строки
QString AppConfig::get_syncDeviceSecret(const QString &id) const
{
    if(id.isEmpty())
        return QString();

    m_conf->beginGroup(QStringLiteral("syncDevices/")+id);
    const QString secret=m_conf->value(QStringLiteral("secret")).toString();
    m_conf->endGroup();
    return secret;
}


void AppConfig::set_syncDeviceSecret(const QString &id, const QString &secret)
{
    if(!isStorableSyncDeviceId(id))
        return;

    if(id.isEmpty() || secret.isEmpty())
        return;

    m_conf->beginGroup(QStringLiteral("syncDevices/")+id);
    m_conf->setValue(QStringLiteral("secret"), secret);
    m_conf->endGroup();
    m_conf->sync();
}


void AppConfig::clear_syncDeviceSecret(const QString &id)
{
    if(!isStorableSyncDeviceId(id))
        return;

    if(id.isEmpty())
        return;

    m_conf->beginGroup(QStringLiteral("syncDevices/")+id);
    m_conf->remove(QStringLiteral("secret"));
    m_conf->remove(QStringLiteral("pendingSecret"));
    m_conf->endGroup();
    m_conf->sync();
}


// Секрет, выданный при спаривании по коду, но ещё не подтверждённый
// первым hello. Отдельный ключ, чтобы случайно не выдать его за текущий
QString AppConfig::get_syncDevicePendingSecret(const QString &id) const
{
    if(id.isEmpty())
        return QString();

    m_conf->beginGroup(QStringLiteral("syncDevices/")+id);
    const QString secret=m_conf->value(QStringLiteral("pendingSecret")).toString();
    m_conf->endGroup();
    return secret;
}


void AppConfig::set_syncDevicePendingSecret(const QString &id,
                                            const QString &secret)
{
    if(!isStorableSyncDeviceId(id))
        return;

    if(id.isEmpty() || secret.isEmpty())
        return;

    m_conf->beginGroup(QStringLiteral("syncDevices/")+id);
    m_conf->setValue(QStringLiteral("pendingSecret"), secret);
    m_conf->endGroup();
    m_conf->sync();
}


void AppConfig::clear_syncDevicePendingSecret(const QString &id)
{
    if(!isStorableSyncDeviceId(id))
        return;

    if(id.isEmpty())
        return;

    m_conf->beginGroup(QStringLiteral("syncDevices/")+id);
    m_conf->remove(QStringLiteral("pendingSecret"));
    m_conf->endGroup();
    m_conf->sync();
}


// Все секреты кольца: легаси-пара (первая) + секреты по устройствам.
// При конфликте побеждает запись устройства (свежее)
QMap<QString, QString> AppConfig::get_syncSecretsRing(void) const
{
    QMap<QString, QString> ring;

    const QString legacyId=get_syncPairedDeviceId();
    const QString legacySecret=get_syncPairingSecret();

    if(!legacyId.isEmpty() && !legacySecret.isEmpty())
        ring.insert(legacyId, legacySecret);

    m_conf->beginGroup(QStringLiteral("syncDevices"));
    const QStringList ids=m_conf->childGroups();
    m_conf->endGroup();

    for(const QString &id : ids)
    {
        const QString secret=get_syncDeviceSecret(id);

        if(!secret.isEmpty())
            ring.insert(id, secret);
    }

    return ring;
}


void AppConfig::clear_syncSecretsRing(void)
{
    set_syncPairingSecret(QString());
    set_syncPairedDeviceId(QString());

    m_conf->beginGroup(QStringLiteral("syncDevices"));
    const QStringList ids=m_conf->childGroups();
    m_conf->endGroup();

    for(const QString &id : ids)
        clear_syncDeviceSecret(id);

    m_conf->sync();
}


bool AppConfig::hasSyncPairing(void) const
{
    return !get_syncSecretsRing().isEmpty();
}



// Последний хост ручного синка из окна Sync devices.
// Подставляется в поле ввода, чтобы не набирать IP каждый раз
QString AppConfig::get_syncLastHost(void)
{
    return m_conf->value("syncLastHost", QString()).toString();
}


bool AppConfig::set_syncLastHost(const QString &host)
{
    m_conf->setValue("syncLastHost", host);
    return true;
}


bool AppConfig::get_syncAskStrategy(void)
{
    return m_conf->value("syncAskStrategy", false).toBool();
}


void AppConfig::set_syncAskStrategy(bool value)
{
    m_conf->setValue("syncAskStrategy", value);
}


bool AppConfig::get_syncDebugEnabled(void)
{
    // Гарда m_conf как в деструкторе (fix/537): headless-тесты ходят
    // без инициализированного конфига, без проверки - SIGSEGV
    // в SyncTracer на любом touchNote (fix/628 чинил только прод)
    if(m_conf==nullptr)
        return false;

    return m_conf->value("syncDebugEnabled", false).toBool();
}


void AppConfig::set_syncDebugEnabled(bool value)
{
    m_conf->setValue("syncDebugEnabled", value);
}


bool AppConfig::get_syncServerAutostart(void)
{
    return m_conf->value("syncServerAutostart", false).toBool();
}


void AppConfig::set_syncServerAutostart(bool value)
{
    m_conf->setValue("syncServerAutostart", value);
}


bool AppConfig::get_syncPairingBlocked(void)
{
    return m_conf->value("syncPairingBlocked", false).toBool();
}


void AppConfig::set_syncPairingBlocked(bool value)
{
    m_conf->setValue("syncPairingBlocked", value);
    emit syncServerSettingsChanged();
}


bool AppConfig::get_syncPairBindIp(void)
{
    return m_conf->value("syncPairBindIp", false).toBool();
}


void AppConfig::set_syncPairBindIp(bool value)
{
    m_conf->setValue("syncPairBindIp", value);
    emit syncServerSettingsChanged();
}


QString AppConfig::get_syncAdvertiseHost(void)
{
    return m_conf->value("syncAdvertiseHost", QString()).toString().trimmed();
}


void AppConfig::set_syncAdvertiseHost(const QString &host)
{
    m_conf->setValue("syncAdvertiseHost", host.trimmed());
    emit syncServerSettingsChanged();
}


bool AppConfig::get_syncTlsEnabled(void)
{
    return m_conf->value("syncTlsEnabled", false).toBool();
}


void AppConfig::set_syncTlsEnabled(bool value)
{
    m_conf->setValue("syncTlsEnabled", value);
    emit syncServerSettingsChanged();
}


QString AppConfig::get_syncTlsCertPath(void)
{
    return m_conf->value("syncTlsCertPath", QString()).toString();
}


void AppConfig::set_syncTlsCertPath(const QString &path)
{
    m_conf->setValue("syncTlsCertPath", path);
    emit syncServerSettingsChanged();
}


QString AppConfig::get_syncTlsKeyPath(void)
{
    return m_conf->value("syncTlsKeyPath", QString()).toString();
}


void AppConfig::set_syncTlsKeyPath(const QString &path)
{
    m_conf->setValue("syncTlsKeyPath", path);
    emit syncServerSettingsChanged();
}


QString AppConfig::get_syncTlsFingerprint(void)
{
    return m_conf->value("syncTlsFingerprint", QString()).toString();
}


void AppConfig::set_syncTlsFingerprint(const QString &fingerprint)
{
    m_conf->setValue("syncTlsFingerprint", fingerprint);
    emit syncServerSettingsChanged();
}


int AppConfig::get_syncTlsClientMode(void)
{
    return m_conf->value("syncTlsClientMode", 1).toInt(); // Prefer по умолчанию (fix/370)
}


void AppConfig::set_syncTlsClientMode(int mode)
{
    m_conf->setValue("syncTlsClientMode", qBound(0, mode, 2));
    emit syncServerSettingsChanged();
}


namespace
{
QString tlsPinKey(const QString &host, quint16 port)
{
    QString safe=host.trimmed().toLower();

    // QSettings: '/' разделяет группы, ':' в IPv6 заменяем на '_'
    safe.replace(QLatin1Char('/'), QLatin1Char('_'));
    safe.replace(QLatin1Char(':'), QLatin1Char('_'));

    return QStringLiteral("syncTlsPins/%1_%2").arg(safe).arg(port);
}
}


QString AppConfig::get_syncTlsPin(const QString &host, quint16 port) const
{
    if(host.trimmed().isEmpty())
        return QString();

    return m_conf->value(tlsPinKey(host, port)).toString();
}


void AppConfig::set_syncTlsPin(const QString &host, quint16 port,
                               const QString &fingerprint)
{
    if(host.trimmed().isEmpty())
        return;

    m_conf->setValue(tlsPinKey(host, port), fingerprint);
    m_conf->sync();
}


void AppConfig::clear_syncTlsPin(const QString &host, quint16 port)
{
    if(host.trimmed().isEmpty())
        return;

    m_conf->remove(tlsPinKey(host, port));
    m_conf->sync();
}


bool AppConfig::get_syncToolbarNative(void)
{
    return m_conf->value("syncToolbarNative", true).toBool();
}


void AppConfig::set_syncToolbarNative(bool value)
{
    m_conf->setValue("syncToolbarNative", value);
}


bool AppConfig::get_syncBgPush(void)
{
    return m_conf->value("syncBgPush", true).toBool();
}


void AppConfig::set_syncBgPush(bool value)
{
    m_conf->setValue("syncBgPush", value);
}


bool AppConfig::get_syncBgPull(void)
{
    return m_conf->value("syncBgPull", true).toBool();
}


void AppConfig::set_syncBgPull(bool value)
{
    m_conf->setValue("syncBgPull", value);
}


QString AppConfig::get_syncPreviewActions(void)
{
    return m_conf->value("syncPreviewActions", QString()).toString();
}


void AppConfig::set_syncPreviewActions(const QString &value)
{
    m_conf->setValue("syncPreviewActions", value);
}


// Известные sync-устройства: сервер пишет всех кто стучался в hello,
// клиент — тех к кому ходил на синк (с IP и портом для кнопки Sync now)
QList<AppConfig::SyncDeviceInfo> AppConfig::get_syncDevices(void)
{
    QList<SyncDeviceInfo> out;

    m_conf->beginGroup(QStringLiteral("syncDevices"));
    const QStringList ids=m_conf->childGroups();
    m_conf->endGroup();

    for(const QString &id : ids)
    {
        m_conf->beginGroup(QStringLiteral("syncDevices/")+id);

        SyncDeviceInfo info;
        info.id=id;
        info.name=m_conf->value(QStringLiteral("name")).toString();
        info.lastIp=m_conf->value(QStringLiteral("lastIp")).toString();
        info.port=m_conf->value(QStringLiteral("port"), 47777).toInt();
        info.firstSeen=m_conf->value(QStringLiteral("firstSeen"), 0).toLongLong();
        info.lastSeen=m_conf->value(QStringLiteral("lastSeen"), 0).toLongLong();
        info.canServe=m_conf->value(QStringLiteral("canServe"), true).toBool();
        info.pairOffer=m_conf->value(QStringLiteral("pairOffer"), false).toBool();
        info.lastMutual=m_conf->value(QStringLiteral("lastMutual"), 0).toLongLong();
        info.lastSync=m_conf->value(QStringLiteral("lastSync"), 0).toLongLong();
        info.lastSyncOk=m_conf->value(QStringLiteral("lastSyncOk"), false).toBool();
        info.lastSyncSummary=
            m_conf->value(QStringLiteral("lastSyncSummary")).toString();
        info.tls=m_conf->value(QStringLiteral("tls"), false).toBool();
        info.tlsFingerprint=
            m_conf->value(QStringLiteral("tlsFingerprint")).toString();
        info.enc=m_conf->value(QStringLiteral("enc"), false).toBool();

        m_conf->endGroup();

        out << info;
    }

    return out;
}


void AppConfig::touch_syncDevice(const QString &id, const QString &name,
                                 const QString &lastIp, int port,
                                 bool canServe)
{
    if(!isStorableSyncDeviceId(id))
    {
        qWarning() << "AppConfig: ignoring sync device with unstorable id";
        return;
    }

    // Самого себя в устройства не пишем: hello на свой же адрес иначе
    // добавляет серверу (и клиенту) строку-дубликат самого себя
    if(id==get_syncDeviceId())
        return;

    // Кап на неизвестные устройства: hello неаутентифицирован, спам
    // случайными id иначе бесконечно раздувает conf.ini и диск.
    m_conf->beginGroup(QStringLiteral("syncDevices"));
    const bool isKnown=m_conf->childGroups().contains(id);
    const int deviceCount=m_conf->childGroups().size();
    m_conf->endGroup();

    if(!isKnown && deviceCount>=64)
    {
        qWarning() << "AppConfig: sync device limit reached, ignoring" << id;
        return;
    }

    m_conf->beginGroup(QStringLiteral("syncDevices/")+id);

    const qint64 now=QDateTime::currentMSecsSinceEpoch();

    if(!m_conf->contains(QStringLiteral("firstSeen")))
        m_conf->setValue(QStringLiteral("firstSeen"), now);

    if(!name.isEmpty())
        m_conf->setValue(QStringLiteral("name"), name);

    // lastIp: адрес, где устройство видели в последний раз (DHCP меняет
    // адреса, это подсказка для Sync now, а не постоянный адрес)
    if(!lastIp.isEmpty())
    {
        m_conf->setValue(QStringLiteral("lastIp"), lastIp);
        m_conf->setValue(QStringLiteral("port"), port);
    }

    m_conf->setValue(QStringLiteral("lastSeen"), now);

    // Пишем только отрицательное значение: у старых записей поля нет
    // (считаем, что сервер умеет), а сканы/ручные touch не должны
    // «повышать» телефон до хаба
    if(!canServe)
        m_conf->setValue(QStringLiteral("canServe"), false);

    m_conf->endGroup();

    // Сразу на диск: серверный процесс часто убивают сигналом,
    // без sync() строка пира (и адрес для обратного синка) потеряется
    m_conf->sync();

    emit syncDevicesChanged();
}


bool AppConfig::remove_syncDevice(const QString &id)
{
    if(id.isEmpty())
        return false;

    m_conf->beginGroup(QStringLiteral("syncDevices"));

    if(!m_conf->childGroups().contains(id))
    {
        m_conf->endGroup();
        return false;
    }

    m_conf->endGroup();
    m_conf->remove(QStringLiteral("syncDevices/")+id);

    // Сразу на диск, см. touch_syncDevice
    m_conf->sync();

    emit syncDevicesChanged();
    return true;
}


// Входящий запрос на пару / взаимность / сброс флага.
// Флаги живут отдельно от touch (он только факты появления и адрес)
void AppConfig::set_syncDeviceOffer(const QString &id, bool notify)
{
    if(!isStorableSyncDeviceId(id))
        return;

    if(id.isEmpty())
        return;

    // Попап хаба — только на переходе в запрос: повторные pairRequest
    // от того же устройства не должны плодить окна
    const bool wasOffer=m_conf->value(QStringLiteral("syncDevices/")+id
                                      +QStringLiteral("/pairOffer"), false).toBool();

    // Флаг ПЕРЕД touch: touch сигналит syncDevicesChanged, и окно читает
    // конфиг ровно по этому сигналу — при прежнем порядке сигнал прилетал
    // ДО записи флага и статус висел протухшим
    m_conf->setValue(QStringLiteral("syncDevices/")+id
                     +QStringLiteral("/pairOffer"), true);
    touch_syncDevice(id, QString());

    if(!wasOffer && notify)
    {
        QString name;

        for(const SyncDeviceInfo &info : get_syncDevices())
            if(info.id==id)
            {
                name=info.name;
                break;
            }

        emit syncPairRequestArrived(id, name);
    }
}


void AppConfig::clear_syncDeviceOffer(const QString &id)
{
    if(!isStorableSyncDeviceId(id))
        return;

    if(id.isEmpty())
        return;

    m_conf->setValue(QStringLiteral("syncDevices/")+id
                     +QStringLiteral("/pairOffer"), false);

    emit syncDevicesChanged();
}


void AppConfig::set_syncDeviceMutual(const QString &id)
{
    if(!isStorableSyncDeviceId(id))
        return;

    if(id.isEmpty())
        return;

    // Флаги ПЕРЕД touch: touch сигналит syncDevicesChanged, и окно читает
    // конфиг по сигналу — при прежнем порядке сигнал прилетал ДО записи
    // lastMutual и статус висел "pair-request" (не обновлялся в моменте)
    m_conf->setValue(QStringLiteral("syncDevices/")+id
                     +QStringLiteral("/pairOffer"), false);
    m_conf->setValue(QStringLiteral("syncDevices/")+id
                     +QStringLiteral("/lastMutual"),
                     QDateTime::currentMSecsSinceEpoch());

    touch_syncDevice(id, QString());
}


void AppConfig::set_syncDeviceLastResult(const QString &id, bool ok,
                                        const QString &summary)
{
    if(id.isEmpty())
        return;

    m_conf->setValue(QStringLiteral("syncDevices/")+id
                     +QStringLiteral("/lastSync"),
                     QDateTime::currentMSecsSinceEpoch());
    m_conf->setValue(QStringLiteral("syncDevices/")+id
                     +QStringLiteral("/lastSyncOk"), ok);
    m_conf->setValue(QStringLiteral("syncDevices/")+id
                     +QStringLiteral("/lastSyncSummary"), summary.left(300));
    m_conf->sync();

    emit syncDevicesChanged();
}


void AppConfig::clear_syncDeviceMutual(const QString &id)
{
    if(!isStorableSyncDeviceId(id))
        return;

    if(id.isEmpty())
        return;

    m_conf->setValue(QStringLiteral("syncDevices/")+id
                     +QStringLiteral("/lastMutual"), 0);

    emit syncDevicesChanged();
}


void AppConfig::set_syncDeviceTls(const QString &id, bool tls,
                                  const QString &fingerprint)
{
    if(id.isEmpty())
        return;

    m_conf->beginGroup(QStringLiteral("syncDevices/")+id);
    m_conf->setValue(QStringLiteral("tls"), tls);

    if(fingerprint.isEmpty())
        m_conf->remove(QStringLiteral("tlsFingerprint"));
    else
        m_conf->setValue(QStringLiteral("tlsFingerprint"), fingerprint);

    m_conf->endGroup();
    m_conf->sync();

    emit syncDevicesChanged();
}


void AppConfig::set_syncDeviceEnc(const QString &id, bool enc)
{
    if(!isStorableSyncDeviceId(id))
        return;

    if(id.isEmpty())
        return;

    m_conf->beginGroup(QStringLiteral("syncDevices/")+id);
    m_conf->setValue(QStringLiteral("enc"), enc);
    m_conf->endGroup();
    m_conf->sync();
}


void AppConfig::notifySyncDevicePaired(const QString &id,
                                       const QString &name)
{
    if(id.isEmpty())
        return;

    emit syncDevicePaired(id, name);
}


bool AppConfig::get_syncDeviceEnc(const QString &id) const
{
    if(id.isEmpty())
        return false;

    m_conf->beginGroup(QStringLiteral("syncDevices/")+id);
    const bool enc=m_conf->value(QStringLiteral("enc"), false).toBool();
    m_conf->endGroup();
    return enc;
}


namespace
{
// Задание на отложенный синк живёт сутки: если устройство не пришло,
// оно уже неактуально и не должно срабатывать через неделю
const qint64 PendingScopeTtlMs=24LL*60*60*1000;
}


void AppConfig::set_syncDevicePendingScope(const QString &id,
                                           const QString &branchId,
                                           const QString &branchName)
{
    if(id.isEmpty() || branchId.isEmpty())
        return;

    const QString taskId=QUuid::createUuid().toString(QUuid::WithoutBraces);

    m_conf->beginGroup(QStringLiteral("syncDevices/")+id);
    m_conf->setValue(QStringLiteral("pendingScopeTask"), taskId);
    m_conf->setValue(QStringLiteral("pendingScopeBranch"), branchId);
    m_conf->setValue(QStringLiteral("pendingScopeName"), branchName);
    m_conf->setValue(QStringLiteral("pendingScopeAt"),
                     QDateTime::currentMSecsSinceEpoch());
    m_conf->endGroup();
    m_conf->sync();

    emit syncDevicesChanged();
}


bool AppConfig::get_syncDevicePendingScope(const QString &id,
                                           QString *branchId,
                                           QString *branchName,
                                           QString *taskId)
{
    if(id.isEmpty())
        return false;

    m_conf->beginGroup(QStringLiteral("syncDevices/")+id);
    const QString branch=
        m_conf->value(QStringLiteral("pendingScopeBranch")).toString();
    const QString name=
        m_conf->value(QStringLiteral("pendingScopeName")).toString();
    const QString task=
        m_conf->value(QStringLiteral("pendingScopeTask")).toString();
    const qint64 at=
        m_conf->value(QStringLiteral("pendingScopeAt"), 0).toLongLong();
    m_conf->endGroup();

    if(branch.isEmpty() || task.isEmpty() || at<=0)
        return false;

    if(QDateTime::currentMSecsSinceEpoch()-at>PendingScopeTtlMs)
    {
        clear_syncDevicePendingScope(id, task);
        return false;
    }

    if(branchId!=nullptr)
        *branchId=branch;

    if(branchName!=nullptr)
        *branchName=name;

    if(taskId!=nullptr)
        *taskId=task;

    return true;
}


void AppConfig::clear_syncDevicePendingScope(const QString &id,
                                             const QString &taskId)
{
    if(id.isEmpty())
        return;

    m_conf->beginGroup(QStringLiteral("syncDevices/")+id);

    // Пустой taskId — снять безусловно; иначе только своё задание,
    // чтобы запоздавший ack не убил новое
    if(!taskId.isEmpty())
    {
        const QString stored=
            m_conf->value(QStringLiteral("pendingScopeTask")).toString();

        if(stored!=taskId)
        {
            m_conf->endGroup();
            return;
        }
    }

    m_conf->remove(QStringLiteral("pendingScopeTask"));
    m_conf->remove(QStringLiteral("pendingScopeBranch"));
    m_conf->remove(QStringLiteral("pendingScopeName"));
    m_conf->remove(QStringLiteral("pendingScopeAt"));
    m_conf->endGroup();
    m_conf->sync();

    emit syncDevicesChanged();
}


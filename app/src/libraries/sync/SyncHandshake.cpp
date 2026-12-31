#include <QDateTime>
#include <QDebug>
#include <QHostAddress>
#include <QHostInfo>
#include <QJsonArray>
#include <QCryptographicHash>
#include <algorithm>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QStringList>

#include "main.h"
#include "SyncHandshake.h"
#include "SyncServer.h"
#include "SyncIdentity.h"
#include "SyncPairCrypto.h"
#include "SyncDataCrypto.h"
#include "SyncPairQr.h"
#include "SyncTls.h"
#include "SyncPairing.h"
#include "SyncDebug.h"
#include "models/appConfig/AppConfig.h"
#include "libraries/GlobalParameters.h"

extern GlobalParameters globalParameters;


namespace
{
QString g_unknownId;
QString g_unknownName;
QString g_lastLocalAddress;

// NAT-хайрпин: под VirtualBox NAT соединение от виртуалки приходит на
// сервер с НАШИМ же адресом (пакет выходит через NAT-движок хоста).
// Писать такой адрес в строку пира нельзя: кнопка Sync now синкнулась бы
// сама с собой. Loopback оставляем — два экземпляра на одной машине
// это валидный стенд тестирования
bool isNonLoopbackLocalAddress(const QString &ip)
{
    if(ip.isEmpty())
        return false;

    const QHostAddress addr(ip);

    if(addr.isNull() || addr.isLoopback())
        return false;

    for(const QHostAddress &local : QNetworkInterface::allAddresses())
        if(local==addr)
            return true;

    return false;
}
}


// Взаимность — редкое событие (первый обмен после спаривания),
// логируем только переход 0 -> now, дальше тихо
void SyncHandshake::noteMutual(AppConfig *config, const QString &id,
                               const char *context)
{
    if(config==nullptr || id.isEmpty())
        return;

    qint64 before=0;

    for(const AppConfig::SyncDeviceInfo &info : config->get_syncDevices())
    {
        if(info.id==id)
        {
            before=info.lastMutual;
            break;
        }
    }

    config->set_syncDeviceMutual(id);

    if(before<=0)
    {
        qDebug() << "SyncHandshake: mutual pairing confirmed with"
                 << id << "(" << context << ")";
        syncDbg("handshake: mutual pairing with "+id+" ("+context+")");
    }
}


// Версия приложения мажор.минор для сверки при handshake.
// Микро не сравниваем: багфиксы не ломают протокол
static QString syncAppVersion(void)
{
    return QStringLiteral("%1.%2")
        .arg(APPLICATION_RELEASE_VERSION)
        .arg(APPLICATION_RELEASE_SUBVERSION);
}


// Белый список линеек, говорящих на одном протоколе sync/1.
// Своя версия — всегда (иначе каждый бамп ронял бы синк внутри линейки).
// Чужие линейки: мажор 1, минор >= 44. Набор полей и хеши зафиксированы;
// минорные display-фичи (favor, expanded) в хеши не входят.
// Несовместимость отображения ловит маркер render, а не номер линейки
// (feat/618, fix/621; то же правило портировано в classic как fix/620)
static bool isKnownSyncApp(const QString &app)
{
    if(app==syncAppVersion())
        return true;

    const QStringList parts=app.split(QLatin1Char('.'));

    return parts.size()==2 && parts.at(0)==QStringLiteral("1")
        && parts.at(1).toInt()>=44;
}


// Белый список форматов базы на проводе: свой — всегда (иначе бамп
// формата ронял бы синк), плюс 1.2 (читают все) и 1.3 (только штамп +
// необязательный favor-атрибут; feat/618: пишем 1.2)
static QString syncFormatVersion(void);

static bool isKnownSyncFormat(const QString &format)
{
    if(format==syncFormatVersion())
        return true;

    return format==QStringLiteral("1.2") || format==QStringLiteral("1.3");
}


// Render-фичи стороны: что гарантированно переживает round-trip
// в тексте заметки (редактирование+сохранение). Базовый набор
// (plain/table/math/ref/image) подразумевается протоколом sync/1
// и не перечисляется. Токены:
//   secret   — закраска секретов (якорь secret)
//   headings — заголовки h1-h6
//   voice    — голосовые пузыри
//   audio    — инлайн-аудио
// Пиры без маркера (classic 1.44) = только базовый набор
QStringList syncRenderFeatures(void)
{
    return QStringList() << QStringLiteral("secret")
                         << QStringLiteral("headings")
                         << QStringLiteral("voice")
                         << QStringLiteral("audio");
}


// Версия формата базы мажор.минор
static QString syncFormatVersion(void)
{
    return QStringLiteral("%1.%2")
        .arg(CURRENT_FORMAT_VERSION)
        .arg(CURRENT_FORMAT_SUBVERSION);
}




// Каноническая сериализация JSON тела для body-MAC (fix/370): ключи
// объектов сортируются рекурсивно, чтобы отправитель и приёмник
// считали один и тот же хеш независимо от порядка вставки на проводе
QByteArray canonicalJsonValue(const QJsonValue &value)
{
    if(value.isNull())
        return QByteArrayLiteral("null");

    if(value.isBool())
        return value.toBool() ? QByteArrayLiteral("true") : QByteArrayLiteral("false");

    if(value.isDouble() || value.isString())
    {
        const QString json=QString::fromUtf8(
            QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact));
        return json.mid(1, json.size()-2).toUtf8();
    }

    if(value.isArray())
    {
        QByteArray out="[";

        for(const QJsonValue &item : value.toArray())
        {
            if(out.size()>1)
                out+=",";

            out+=canonicalJsonValue(item);
        }

        return out+"]";
    }

    const QJsonObject object=value.toObject();
    QStringList keys=object.keys();
    std::sort(keys.begin(), keys.end());

    QByteArray out="{";
    bool first=true;

    foreach(const QString &key, keys)
    {
        if(!first)
            out+=",";

        first=false;
        out+=canonicalJsonValue(QJsonValue(key));
        out+=":";
        out+=canonicalJsonValue(object.value(key));
    }

    return out+"}";
}


// SHA-256 канонического тела без служебных полей аутентификации
QString bodyAuthHash(const QJsonObject &body)
{
    QJsonObject stripped=body;
    stripped.remove(QStringLiteral("_dev"));
    stripped.remove(QStringLiteral("_ts"));
    stripped.remove(QStringLiteral("_proof"));
    stripped.remove(QStringLiteral("_enc"));

    return QString::fromLatin1(QCryptographicHash::hash(
        canonicalJsonValue(stripped), QCryptographicHash::Sha256).toHex());
}

QJsonObject SyncHandshake::buildDataAuth(AppConfig *config,
                                         const QString &route,
                                         const QJsonObject &body,
                                         const QString &peerSecret)
{
    QJsonObject answer=body;

    if(config==nullptr)
        return answer;

    const qint64 ts=QDateTime::currentMSecsSinceEpoch();
    const QString deviceId=config->get_syncDeviceId();

    // Секрет именно под этот пир (кольцо на 4-5 устройств);
    // пусто — легаси-одиночка для совместимости
    const QString secret=peerSecret.isEmpty()
        ? config->get_syncPairingSecret() : peerSecret;

    answer[QStringLiteral("_dev")]=deviceId;
    answer[QStringLiteral("_ts")]=ts;
    // Proof покрывает и тело (fix/370): MITM в LAN не подменит
    // запрос, не зная секрета пары
    answer[QStringLiteral("_proof")]=
        SyncIdentity::hmacProof(secret,
                                QByteArray::number(ts)
                                +deviceId.toLatin1()+route.toLatin1()
                                +bodyAuthHash(body).toLatin1());
    return answer;
}


bool SyncHandshake::checkDataAuth(AppConfig *config, const QString &route,
                                  const QJsonObject &body, qint64 now,
                                  QString &detail)
{
    if(config==nullptr || !config->hasSyncPairing())
    {
        detail=QStringLiteral("not paired");
        return false;
    }

    const QString deviceId=body.value(QStringLiteral("_dev")).toString();
    const qint64 ts=body.value(QStringLiteral("_ts")).toVariant().toLongLong();
    const QString proof=body.value(QStringLiteral("_proof")).toString();

    if(deviceId.isEmpty() || ts<=0 || proof.isEmpty())
    {
        detail=QStringLiteral("missing auth fields");
        return false;
    }

    if(qAbs(now-ts)>maxDataTsSkewMs)
    {
        detail=QStringLiteral("stale request");
        return false;
    }

    // Секрет именно под заявившегося пира (у каждого свой).
    // Неизвестный пир — тоже отказ, но внятным текстом: сервер видит
    // кто стучался (строка пишется) и ждет Pair/Accept
    const QStringList candidates=
        SyncIdentity::candidateDataSecrets(config, deviceId);

    if(candidates.isEmpty())
    {
        detail=QStringLiteral("unknown device, pair it first");
        return false;
    }

    const QString authHash=bodyAuthHash(body);

    for(const QString &secret : candidates)
    {
        const QString expected=
            SyncIdentity::hmacProof(secret,
                                    QByteArray::number(ts)
                                    +deviceId.toLatin1()+route.toLatin1()
                                    +authHash.toLatin1());

        if(SyncPairCrypto::constantTimeEquals(proof.toLatin1(),
                                                 expected.toLatin1()))
        {
            // Anti-replay для plain-маршрутов (fix/419), как в enc-пути:
            // тот же proof (ts+маршрут+тело) второй раз в окне часов —
            // повтор перехваченного запроса, не новая работа клиента
            // (клиент каждый вызов строит свежий ts)
            static QMap<QString, qint64> seenProofs;
            const QString replayKey=deviceId+QLatin1Char('|')+proof;

            if(seenProofs.contains(replayKey))
            {
                detail=QStringLiteral("replayed request");
                return false;
            }

            seenProofs.insert(replayKey, ts);

            if(seenProofs.size()>4096)
            {
                auto it=seenProofs.begin();

                while(it!=seenProofs.end())
                {
                    if(now-it.value()>maxDataTsSkewMs)
                        it=seenProofs.erase(it);
                    else
                        ++it;
                }
            }

            return true;
        }
    }

    detail=QStringLiteral("bad proof");
    return false;
}


QJsonObject SyncHandshake::buildHello(AppConfig *config, qint64 clientTime,
                                        bool pairRequest,
                                        const QString &peerSecret,
                                        const QString &sessionB64)
{
    QJsonObject hello;
    hello[QStringLiteral("proto")]=QStringLiteral("sync/1");
    hello[QStringLiteral("pair2")]=1;
    hello[QStringLiteral("app")]=syncAppVersion();
    hello[QStringLiteral("format")]=syncFormatVersion();
    hello[QStringLiteral("render")]=QJsonArray::fromStringList(syncRenderFeatures());
    hello[QStringLiteral("deviceId")]=config->get_syncDeviceId();
    hello[QStringLiteral("deviceName")]=config->get_syncDeviceName();
    hello[QStringLiteral("canServe")]=true;
    hello[QStringLiteral("groupId")]=config->get_syncGroupId();
    hello[QStringLiteral("clientTime")]=clientTime;

    // Запрос в пару — явный флаг: сервер отличит "стучусь" от "синк",
    // запишет входящий запрос для Accept и ответит pairPending
    if(pairRequest)
        hello[QStringLiteral("pairRequest")]=true;

    // Доказательство владения секретом: HMAC от (время + id).
    // Это старый proof: его проверяет и старый сервер, поэтому он
    // остаётся для совместимости. Новый proof2 покрывает всё hello
    // (включая enc/session/pairRequest/groupId) и используется, когда
    // обе стороны умеют data-шифрование.
    const QString secret=peerSecret.isEmpty()
        ? config->get_syncPairingSecret() : peerSecret;
    QString proof;
    QString proof2;

    if(!secret.isEmpty())
    {
        proof=SyncIdentity::hmacProof(
            secret,
            QByteArray::number(clientTime)+config->get_syncDeviceId().toLatin1());

        if(!sessionB64.isEmpty())
        {
            hello[QStringLiteral("enc")]=1;
            hello[QStringLiteral("session")]=sessionB64;

            proof2=SyncIdentity::hmacProof(
                secret,
                SyncDataCrypto::helloRequestChallenge(
                    config->get_syncDeviceId(), clientTime, sessionB64,
                    config->get_syncGroupId(),
                    config->get_syncDeviceName(), pairRequest, true));
        }
    }

    hello[QStringLiteral("proof")]=proof;

    if(!proof2.isEmpty())
        hello[QStringLiteral("proof2")]=proof2;

    return hello;
}


SyncHelloResult SyncHandshake::checkHello(const QJsonObject &hello,
                                          AppConfig *config, qint64 serverTime)
{
    SyncHelloResult result;
    result.serverTime=serverTime;

    // 1. Версии: протокол строго, приложение и формат — по белым спискам.
    // Разные линейки (classic 1.44, heavy 1.241, mobile) синкаются одним
    // протоколом sync/1: набор полей и хеши зафиксированы, favor и прочие
    // display-атрибуты в хеши не входят и остаются локальными.
    // Формат 1.2/1.3 читают все (1.3 — только штамп + favor-атрибут).
    // Несовместимость отображения (секреты, h1, voice) ловит маркер
    // render (п. 1а), а не номер версии. Порт feat/618 (интероп)
    const QString proto=hello.value(QStringLiteral("proto")).toString();
    const QString app=hello.value(QStringLiteral("app")).toString();
    const QString format=hello.value(QStringLiteral("format")).toString();

    if(proto!=QStringLiteral("sync/1") || !isKnownSyncApp(app) ||
       !isKnownSyncFormat(format))
    {
        result.errorCode=QStringLiteral("version-mismatch");
        result.errorText=QStringLiteral("Sync versions differ, update both sides. "
                                        "ours app=%1 format=%2, theirs app=%3 format=%4")
            .arg(syncAppVersion(), syncFormatVersion(), app, format);
        return result;
    }

    // 1а. Render-фичи: что пир гарантирует round-trip'ить в тексте заметок.
    // Пусто у старых пиров (1.44 без маркера) = только базовый набор
    // (plain/table/math/ref/image). Использует preview: заметки с фичами,
    // которых нет у пира, помечаются ⚠ и молча не затираются (feat/618)

    // 2. Чужая сеть: обе стороны в группах, группы разные — жесткий отказ.
    // Пустая группа с любой стороны — штатно: первое спаривание или клонирование
    const QString theirGroup=hello.value(QStringLiteral("groupId")).toString();
    const QString ourGroup=config->get_syncGroupId();

    if(!theirGroup.isEmpty() && !ourGroup.isEmpty() && theirGroup!=ourGroup)
    {
        result.errorCode=QStringLiteral("foreign-network");
        result.errorText=QStringLiteral("Device belongs to another sync network. "
                                        "ours group=%1, theirs group=%2. "
                                        "Re-pair with --sync-forget on both sides.")
            .arg(ourGroup, theirGroup);
        return result;
    }

    // 3. Часы: |client-server| больше секунды — блок с подсказкой.
    // Оценка грубая (без компенсации RTT), поэтому порог 1с, а не 0.1:
    // иначе ложные блокировки на джиттере Wi-Fi
    const qint64 clientTime=hello.value(QStringLiteral("clientTime")).toVariant().toLongLong();
    result.skewMs=clientTime-serverTime;

    if(qAbs(result.skewMs)>maxClockSkewMs)
    {
        result.errorCode=QStringLiteral("clock-skew");
        result.errorText=QStringLiteral("Clock difference too large, set the time. "
                                        "skew=%1 ms (limit %2 ms). "
                                        "Compare `date +%s` on both sides.")
            .arg(result.skewMs).arg(maxClockSkewMs);
        return result;
    }

    // 4. Подлинность: есть пара (или pending-секрет после спаривания
    // по коду) — требуем верное доказательство секретом именно под этот
    // пир. Pending принимается наравне с текущим: клиент мог получить
    // новый секрет, а сервер ещё не повысил его (ответ потерялся/не доехал).
    // Секретов нет — устройство девственно чистое, впускаем к спариванию.
    const QString deviceId=hello.value(QStringLiteral("deviceId")).toString();

    // id с разделителями/гигантский не годится ни паре, ни хранилищу
    // (fix/410): режем на входе, до любых QSettings-групп
    if(deviceId.size()>128 || deviceId.contains(QLatin1Char('/'))
       || deviceId.contains(QLatin1Char('\\'))
       || deviceId.contains(QLatin1Char('%'))
       || deviceId.contains(QLatin1Char('['))
       || deviceId.contains(QLatin1Char(']')))
    {
        result.errorCode=QStringLiteral("bad-request");
        result.errorText=QStringLiteral("Malformed device id in hello");
        return result;
    }

    const QString proof=hello.value(QStringLiteral("proof")).toString();
    const QString proof2=hello.value(QStringLiteral("proof2")).toString();
    const QString session=hello.value(QStringLiteral("session")).toString();
    const bool enc=hello.value(QStringLiteral("enc")).toInt(0)==1
                   && !session.isEmpty() && !proof2.isEmpty();
    const QString pending=config->get_syncDevicePendingSecret(deviceId);

    result.paired=config->hasSyncPairing() || !pending.isEmpty();

    if(result.paired)
    {
        const QStringList candidates=
            SyncIdentity::candidateSecrets(config, deviceId);

        bool matched=false;

        const QByteArray encChallenge=enc
            ? SyncDataCrypto::helloRequestChallenge(
                  deviceId, clientTime, session,
                  hello.value(QStringLiteral("groupId")).toString(),
                  hello.value(QStringLiteral("deviceName")).toString(),
                  hello.value(QStringLiteral("pairRequest")).toBool(false), true)
            : QByteArray();

        for(const QString &secret : candidates)
        {
            if(enc)
            {
                const QString expected=SyncIdentity::hmacProof(
                    secret, encChallenge);

                if(!expected.isEmpty()
                   && SyncPairCrypto::constantTimeEquals(proof2.toLatin1(),
                                                          expected.toLatin1()))
                {
                    matched=true;
                    result.matchedPending=!pending.isEmpty() && secret==pending;
                    result.enc=true;
                    result.session=session;
                    result.verifiedSecret=secret;
                    break;
                }

                continue;
            }

            const QString expected=SyncIdentity::hmacProof(
                secret,
                QByteArray::number(clientTime)+deviceId.toLatin1());

            if(!proof.isEmpty() && !expected.isEmpty()
               && SyncPairCrypto::constantTimeEquals(proof.toLatin1(),
                                                      expected.toLatin1()))
            {
                matched=true;
                result.matchedPending=!pending.isEmpty() && secret==pending;
                // Секрет для MAC ответа и в plain-hello (fix/428):
                // клиент проверит, что ответил владелец секрета
                result.verifiedSecret=secret;
                break;
            }
        }

        // Липкий enc на сервере (fix/397): устройство уже ходило
        // зашифрованным hello — plain-hello с тем же секретом теперь
        // отказ, иначе снятие enc/session/proof2 из hello молча
        // даунгрейдило пару в plain (клиентский флаг это ловил
        // только со своей стороны)
        if(matched && !enc && config->get_syncDeviceEnc(deviceId))
        {
            result.errorCode=QStringLiteral("enc-downgrade");
            result.errorText=QStringLiteral("This device previously used encrypted sync, "
                                            "but the hello arrived without enc. "
                                            "Check for a proxy stripping fields or re-pair.");
            return result;
        }

        if(!matched)
        {
            result.errorCode=QStringLiteral("auth-failed");
            result.errorText=QStringLiteral("Pairing check failed: no pairing with this device. "
                                            "Pair via Sync devices (use the one-time code shown "
                                            "on the other device) — existing pairings stay intact. "
                                            "(Full reset only via --sync-forget.)");
            return result;
        }
    }

    result.ok=true;

    // Render-фичи пира (п. 1а): массив строк, пусто = базовый набор.
    // Неизвестные будущие токены пропускаем молча (не блокируем синк),
    // известные несовпадения ловит preview, а не handshake
    for(const QJsonValue &v : hello.value(QStringLiteral("render")).toArray())
        if(v.isString() && !v.toString().isEmpty())
            result.render << v.toString();

    return result;
}


// Проверка legacy-PIN до любого изменения пары (fix/395): раньше
// adoptPairing по стоящему PIN менял секрет в кольце без проверки
// proof — любой в LAN «чинил» чужую пару своим hello и ломал жертве
// синк (а на свежем кольце заодно чистил tombstone'ы). Теперь пара
// принимается только с валидным proof под секретом, выведенным из
// PIN, плюс простой lockout после серий неудач с одного адреса
namespace
{
struct PinFailState
{
    int failures=0;
    qint64 lockedUntilMs=0;
};

QMap<QString, PinFailState> &pinFailStates(void)
{
    static QMap<QString, PinFailState> states;
    return states;
}

bool pinProofOk(const QJsonObject &body, AppConfig *config,
                const QString &theirId, const QString &pin,
                const QString &peerIp)
{
    if(config==nullptr || theirId.isEmpty() || pin.isEmpty())
        return false;

    const qint64 now=QDateTime::currentMSecsSinceEpoch();
    const QString key=peerIp+QLatin1Char('|')+theirId;

    // Кап таблицы (fix/431): ключ включает theirId, который задает
    // атакующий — без чистки карта росла без предела
    if(pinFailStates().size()>1024)
    {
        auto it=pinFailStates().begin();

        while(it!=pinFailStates().end())
        {
            if(it.value().lockedUntilMs<=now)
                it=pinFailStates().erase(it);
            else
                ++it;
        }

        if(pinFailStates().size()>1024)
            pinFailStates().clear();
    }

    PinFailState &state=pinFailStates()[key];

    if(state.lockedUntilMs>now)
        return false;

    const QString derived=SyncIdentity::derivePairingSecret(
        config->get_syncDeviceId(), theirId, pin);

    if(derived.isEmpty())
        return false;

    const qint64 clientTime=body.value(QStringLiteral("clientTime"))
                                .toVariant().toLongLong();
    const QString proof=body.value(QStringLiteral("proof")).toString();
    const QString proof2=body.value(QStringLiteral("proof2")).toString();
    const QString session=body.value(QStringLiteral("session")).toString();

    bool ok=false;

    if(body.value(QStringLiteral("enc")).toInt(0)==1
       && !session.isEmpty() && !proof2.isEmpty())
    {
        const QString expected=SyncIdentity::hmacProof(derived,
            SyncDataCrypto::helloRequestChallenge(
                theirId, clientTime, session,
                body.value(QStringLiteral("groupId")).toString(),
                body.value(QStringLiteral("deviceName")).toString(),
                body.value(QStringLiteral("pairRequest")).toBool(false),
                true));

        ok=!expected.isEmpty()
            && SyncPairCrypto::constantTimeEquals(proof2.toLatin1(),
                                                  expected.toLatin1());
    }
    else if(!proof.isEmpty())
    {
        const QString expected=SyncIdentity::hmacProof(derived,
            QByteArray::number(clientTime)+theirId.toLatin1());

        ok=!expected.isEmpty()
            && SyncPairCrypto::constantTimeEquals(proof.toLatin1(),
                                                  expected.toLatin1());
    }

    if(ok)
    {
        pinFailStates().remove(key);
    }
    else
    {
        state.failures++;

        if(state.failures>=5)
        {
            state.lockedUntilMs=now+60000;
            state.failures=0;
            qWarning() << "SyncHandshake: legacy PIN locked for"
                       << key << "after repeated bad proofs";
        }
    }

    return ok;
}
}

void SyncHandshake::registerRoutes(SyncServer *server, AppConfig *config,
                                    const QString &pairingPin)
{
    clearUnknown();
    g_lastLocalAddress.clear();
    SyncPairing::clearAll();
    SyncDataCrypto::clearAllSessions();
    pinFailStates().clear();

    // Спаривание по одноразовому коду (sync/2). Отдельный маршрут:
    // не зависит от hello, поэтому работает и при auth-failed/foreign-network
    // (клиент сбросил пару, а сервер ещё помнит старую).
    server->addRoute(QStringLiteral("POST /pair-begin"),
                     [server, config](const QJsonObject &request) -> QJsonObject {
        if(config->get_syncPairingBlocked())
            return SyncPairing::disabledAnswer();

        return SyncPairing::handleBegin(
            config->get_syncDeviceId(),
            request,
            QDateTime::currentMSecsSinceEpoch(),
            server->lastPeerAddress(),
            config->get_syncPairBindIp(),
            [config](const QString &id) {
                return config->get_syncDevicePendingSecret(id);
            },
            [config](const QString &id, const QString &secret) {
                config->set_syncDevicePendingSecret(id, secret);
            });
    });

    // Замыкание держит только указатели на долгоживущие объекты
    // (сервер и конфиг переживают все соединения)
    server->addRoute(QStringLiteral("POST /hello"),
                     [server, config, pairingPin](const QJsonObject &body) -> QJsonObject {
        const qint64 now=QDateTime::currentMSecsSinceEpoch();
        g_lastLocalAddress=server->lastLocalAddress();
        SyncHelloResult r=checkHello(body, config, now);

        const QString theirId=body.value(QStringLiteral("deviceId")).toString();
        const QString theirName=body.value(QStringLiteral("deviceName")).toString();
        const bool theirCanServe=body.value(QStringLiteral("canServe"))
                                      .toBool(true);

        // Proof сошёлся с pending-секретом (выдан по одноразовому коду):
        // это и есть подтверждение, что клиент его получил. Повышаем
        // pending -> current и гасим код: он больше не нужен
        if(r.ok && r.matchedPending && !theirId.isEmpty()
           && theirId!=config->get_syncDeviceId())
        {
            if(SyncIdentity::promotePendingSecret(config, theirId))
            {
                SyncPairing::consumeCode(theirId);
                SyncPairing::notePromoted(theirId);

                QString pairedName=theirName;

                if(pairedName.isEmpty())
                    for(const AppConfig::SyncDeviceInfo &info
                        : config->get_syncDevices())
                        if(info.id==theirId)
                        {
                            pairedName=info.name;
                            break;
                        }

                config->notifySyncDevicePaired(theirId, pairedName);

                qDebug() << "SyncHandshake: pending pair secret promoted for"
                         << pairedName << "(" << theirId << ")";
                syncDbg("handshake: pending secret promoted for "+theirId);
            }
        }

        // Hello от самого себя (клиент стукнулся на свой же адрес):
        // ничего не записываем (ни строку, ни группу, ни mutual) и отказываем
        // внятно. Иначе сервер добавляет сам себя в устройства, а клиент
        // "успешно синкается" сам с собой
        if(!theirId.isEmpty() && theirId==config->get_syncDeviceId())
        {
            QJsonObject selfAnswer;
            selfAnswer[QStringLiteral("ok")]=false;
            selfAnswer[QStringLiteral("pair2")]=1;
            selfAnswer[QStringLiteral("serverTime")]=now;
            selfAnswer[QStringLiteral("paired")]=false;
            selfAnswer[QStringLiteral("deviceId")]=config->get_syncDeviceId();
            selfAnswer[QStringLiteral("deviceName")]=config->get_syncDeviceName();
            selfAnswer[QStringLiteral("groupId")]=config->get_syncGroupId();
            selfAnswer[QStringLiteral("error")]=QStringLiteral("self-hello");
            selfAnswer[QStringLiteral("detail")]=QStringLiteral("Sync with itself is not allowed: this server is that device. Check the address.");
            return selfAnswer;
        }

        // Пир постучался — запоминаем для окна Sync devices.
        // Видимость НЕ зависит от успеха hello: иначе админ не видит
        // кто пытался (кейс "клиент пишет secrets differ, а сервер его
        // даже не видит"). Доверия запись не дает: пара/mutual отдельно.
        // IP берем из сокета (в hello его нет). Порт не затираем:
        // слушающий порт пира нам неизвестен, оставляем какой был
        // (или дефолт 47777 у новой строки)
        int peerPort=47777;
        bool knownDevice=false;

        for(const AppConfig::SyncDeviceInfo &known : config->get_syncDevices())
        {
            if(known.id==theirId)
            {
                peerPort=known.port;
                knownDevice=true;
                break;
            }
        }

        const QString peerIp=server->lastPeerAddress();

        // Подтверждённый hello (proof сошёлся) — пишем адрес/имя/порт.
        // Неподтверждённый НЕ должен перезаписывать адрес уже известного
        // устройства: иначе любой в LAN присылает чужой deviceId и уводит
        // «Sync now» на свой IP. Неизвестного всё же показываем в окне
        // спаривания, но без адреса; список ограничен в AppConfig.
        if(r.ok)
            config->touch_syncDevice(theirId, theirName,
                                     isNonLoopbackLocalAddress(peerIp) ? QString()
                                                                       : peerIp,
                                     peerPort, theirCanServe);
        else if(!knownDevice)
            config->touch_syncDevice(theirId, theirName.left(64),
                                     isNonLoopbackLocalAddress(peerIp) ? QString()
                                                                       : peerIp,
                                     47777, theirCanServe);

        QString warning;

        // Починка пары: proof чужой, но PIN предъявлен — значит оператор
        // осознанно переспаривает (второй стороне сбросили состояние).
        // Предупреждаем, но принимаем; строже — позже.
        // Без PIN здесь делать нечего: строгий отказ уходит как есть
        if(!r.ok && r.errorCode==QStringLiteral("auth-failed")
           && !pairingPin.isEmpty()
           && !theirId.isEmpty()
           && theirId!=config->get_syncDeviceId()
           && pinProofOk(body, config, theirId, pairingPin,
                         server->lastPeerAddress()))
        {
            if(SyncIdentity::adoptPairing(config, theirId, pairingPin))
            {
                r.ok=true;
                r.paired=true;
                r.errorCode.clear();
                r.errorText.clear();

                warning=QStringLiteral("secret mismatch, re-paired via legacy PIN "
                                       "with %1 (id %2), continuing with warning")
                    .arg(theirName, theirId);

                // Видно всегда, не только под дебагом: событие редкое и важное
                qDebug() << "SyncHandshake:" << warning;
                syncDbg("handshake: "+warning);

                SyncHandshake::noteMutual(config, theirId, "re-pair via PIN");
            }
        }

        // Чужая сеть, но PIN предъявлен: раз оператор ввел общий PIN —
        // это согласие, хаб (мы, сервер) — источник правды по группе.
        // Перевыводим secret под эту пару и велим споку взять нашу группу.
        // Без PIN — строгий отказ как был (лечится --sync-forget с одной
        // стороны: пустая группа втягивается автоматически)
        if(!r.ok && r.errorCode==QStringLiteral("foreign-network")
           && !pairingPin.isEmpty()
           && !theirId.isEmpty()
           && theirId!=config->get_syncDeviceId()
           && pinProofOk(body, config, theirId, pairingPin,
                         server->lastPeerAddress()))
        {
            if(SyncIdentity::adoptPairing(config, theirId, pairingPin))
            {
                r.ok=true;
                r.paired=true;
                r.errorCode.clear();
                r.errorText.clear();

                warning=QStringLiteral("different network (ours %1, theirs %2): "
                                       "re-paired via legacy PIN with %3, adopt our group %1")
                    .arg(config->get_syncGroupId(),
                         body.value(QStringLiteral("groupId")).toString(),
                         theirName);

                qDebug() << "SyncHandshake:" << warning;
                syncDbg("handshake: "+warning);

                SyncHandshake::noteMutual(config, theirId, "foreign network join");
            }
        }

        QJsonObject answer;
        answer[QStringLiteral("ok")]=r.ok;
        answer[QStringLiteral("pair2")]=1;
        answer[QStringLiteral("serverTime")]=r.serverTime;
        answer[QStringLiteral("skewMs")]=r.skewMs;
        answer[QStringLiteral("paired")]=r.paired;

        // Себя называем всегда: клиент показывает имя/фингерпринт сервера
        // при спаривании, сверяет группу и считает детерминированный groupId.
        // app/format/render — для диагностики и маркера render (feat/618):
        // клиент сверяет совместимость и предупреждает о фичах,
        // которых нет у пира
        answer[QStringLiteral("deviceId")]=config->get_syncDeviceId();
        answer[QStringLiteral("deviceName")]=config->get_syncDeviceName();
        answer[QStringLiteral("groupId")]=config->get_syncGroupId();
        answer[QStringLiteral("app")]=syncAppVersion();
        answer[QStringLiteral("format")]=syncFormatVersion();
        answer[QStringLiteral("render")]=QJsonArray::fromStringList(syncRenderFeatures());

        // Запрос в пару: сервер генерирует код и показывает его оператору.
        // Делаем это ДО возврата ошибки: при auth-failed/foreign-network
        // клиент тоже должен получить pairCodeRequired и попросить код,
        // иначе повторное спаривание после сброса одной стороны невозможно.
        const bool pairReq=body.value(QStringLiteral("pairRequest"))
                               .toBool(false);

        // Уже спаренному устройству код по одному лишь pairRequest не
        // выдаем (fix/427): deviceId публичен (discovery/hello), а
        // auth-failed у такого пира ошибочно считался «не спарен».
        // Иначе атакующий перевыпускал код (в headless он в stdout) и
        // перехватывал пару. Перепарить после сброса клиента можно
        // явным «Show code» на хабе (showCode сам зовет ensureCode)
        const bool alreadyPaired=
            !SyncIdentity::secretForPeer(config, theirId).isEmpty();

        if(pairReq && !theirId.isEmpty() && !alreadyPaired
           && r.errorCode!=QStringLiteral("bad-request")
           && theirId!=config->get_syncDeviceId() && !(r.ok && r.paired))
        {
            // Запрет новых пар: не генерируем код и не показываем попап.
            // Уже спаренные устройства сюда не попадают (r.ok && r.paired)
            if(config->get_syncPairingBlocked())
            {
                answer[QStringLiteral("ok")]=false;
                answer[QStringLiteral("error")]=QStringLiteral("pairing-disabled");
                answer[QStringLiteral("detail")]=
                    QStringLiteral("New pairings are blocked on this server. "
                                   "Enable pairing on the server first.");
                return answer;
            }

            qint64 expiresAt=0;
            qint64 lockedUntil=0;
            const QString code=SyncPairing::ensureCode(
                theirId, now, server->lastPeerAddress(),
                config->get_syncPairBindIp(), &expiresAt, &lockedUntil);

            answer[QStringLiteral("pairCodeRequired")]=true;
            answer[QStringLiteral("pairPending")]=true;

            if(!code.isEmpty())
            {
                answer[QStringLiteral("pairCodeExpiresAt")]=expiresAt;

                // Headless-сервер не может показать попап: код печатаем
                // в stdout, чтобы оператор/скрипт прочитал его
                if(globalParameters.getSyncHeadlessMode())
                {
                    // printf, не qInfo: обработчик логов приложения
                    // глотает info при printdebugmessages=false
                    printf("SYNC PAIR CODE %s %s\n",
                           theirId.toLatin1().constData(),
                           SyncPairCrypto::formatCode(code)
                               .toLatin1().constData());

                    QString qrHost=config->get_syncAdvertiseHost();

                    if(qrHost.isEmpty())
                        qrHost=server->lastLocalAddress();

                    if(qrHost.isEmpty())
                        qrHost=SyncTls::primaryAddress();

                    if(qrHost.isEmpty())
                        qrHost=QHostInfo::localHostName();

                    QString qrFingerprint=config->get_syncTlsFingerprint();

                    if(qrFingerprint.isEmpty()
                       && !config->get_syncTlsCertPath().isEmpty())
                        qrFingerprint=SyncTls::certificateFingerprint(
                            config->get_syncTlsCertPath());

                    const QString uri=SyncPairQr::buildUri(
                        qrHost, server->port(), code,
                        config->get_syncTlsEnabled(), qrFingerprint,
                        config->get_syncDeviceName());

                    printf("SYNC PAIR URI %s\n",
                           uri.toUtf8().constData());
                    fflush(stdout);
                }
            }
            else
            {
                answer[QStringLiteral("pairCodeLocked")]=true;

                if(lockedUntil>0)
                    answer[QStringLiteral("pairCodeUntil")]=lockedUntil;
            }

            // Попап на сервере: показать код и имя гостя
            config->set_syncDeviceOffer(theirId);

            qDebug() << "SyncHandshake: pair request from"
                     << theirName << "(" << theirId
                     << "), code" << (code.isEmpty() ? QStringLiteral("locked")
                                                     : QStringLiteral("shown"));
        }

        if(!r.ok)
        {
            answer[QStringLiteral("error")]=r.errorCode;
            answer[QStringLiteral("detail")]=r.errorText;
            return answer;
        }

        // Автосведение групп: пустые с обеих сторон — детерминированный
        // общий groupId (обе стороны считают одинаково, маршрут не нужен).
        // У нас пусто, у гостя есть — принимаем его. Наоборот — гость
        // примет наш сам по тем же правилам на своей стороне.
        // theirId/theirName взяты выше (нужны и починке пары)
        const QString theirGroup=body.value(QStringLiteral("groupId")).toString();

        // Чужой groupId от неаутентифицированного hello не принимаем
        // (fix/434): на девственном хабе любой LAN-хост отравлял группу,
        // после чего честное спаривание упиралось в foreign-network.
        // Для пары без общего секрета есть детерминированный общий id
        if(config->get_syncGroupId().isEmpty())
        {
            if(!theirGroup.isEmpty() && r.ok && !r.verifiedSecret.isEmpty())
                config->set_syncGroupId(theirGroup);
            else if(!theirId.isEmpty())
                config->set_syncGroupId(
                    SyncIdentity::pairGroupId(config->get_syncDeviceId(),
                                              theirId));
        }

        // Неизвестный гость для диалога спаривания на сервере.
        // Запоминаем всегда (нужен id для вывода секрета по PIN),
        // доверяем — только после сверки фингерпринта человеком
        if(!theirId.isEmpty() && theirId!=config->get_syncDeviceId())
        {
            g_unknownId=theirId;
            g_unknownName=theirName;
        }

        // Headless-спаривание: секрета нет, PIN задан флагом. Пара
        // принимается только с proof под производным секретом
        // (fix/395): первый hello без секрета ничего не меняет,
        // клиент выводит тот же secret локально и подтверждает
        // повторным hello — уже с доказуемым знанием PIN.
        // GUI-путь с проверкой фингерпринта — отдельно, через onSyncPairing.
        if(SyncIdentity::secretForPeer(config, theirId).isEmpty()
           && !pairingPin.isEmpty()
           && !theirId.isEmpty()
           && pinProofOk(body, config, theirId, pairingPin,
                         server->lastPeerAddress()))
        {
            SyncIdentity::adoptPairing(config, theirId, pairingPin);
            SyncHandshake::noteMutual(config, theirId, "headless standing PIN");
        }

        if(!warning.isEmpty())
            answer[QStringLiteral("warning")]=warning;

        // Запрос в пару с уже сошедшимся proof (клиент давно спарен):
        // это не запрос, а подтверждение взаимности делом
        if(r.ok && r.paired && pairReq && !theirId.isEmpty()
           && theirId!=config->get_syncDeviceId())
            SyncHandshake::noteMutual(config, theirId, "pair-request proof");

        // Чистый проход обычного hello (proof сошелся с давним секретом,
        // без починок и запросов): взаимность подтверждена делом
        if(r.ok && r.paired && !pairReq && !theirId.isEmpty()
           && theirId!=config->get_syncDeviceId())
            SyncHandshake::noteMutual(config, theirId, "clean hello");

        // enc-ответ: эхо сессии + MAC всего ответа. Клиент проверит,
        // что сервер действительно знает секрет и не подменён в пути
        if(r.enc && !r.verifiedSecret.isEmpty())
        {
            config->set_syncDeviceEnc(theirId, true);

            answer[QStringLiteral("enc")]=1;
            answer[QStringLiteral("session")]=r.session;
            SyncDataCrypto::setActiveSession(theirId, r.session);
        }

        // MAC ответа hello (fix/428): раньше был только в enc, и в plain
        // клиент принимал ответ любого хаба за чистую монету — атакующий
        // в LAN отвечал ok и забирал базу/подсовывал заметки. Теперь
        // MAC шлется и в plain, клиент с секретом его обязан проверить
        if(r.ok && !r.verifiedSecret.isEmpty())
        {
            const QString session=r.enc ? r.session : QString();

            const QByteArray macInput=SyncDataCrypto::helloResponseMacInput(
                theirId, config->get_syncDeviceId(), session,
                body.value(QStringLiteral("clientTime")).toVariant().toLongLong(),
                answer.value(QStringLiteral("serverTime")).toVariant().toLongLong(),
                answer.value(QStringLiteral("ok")).toBool(),
                answer.value(QStringLiteral("paired")).toBool(),
                answer.value(QStringLiteral("groupId")).toString(),
                answer.value(QStringLiteral("deviceName")).toString(),
                answer.value(QStringLiteral("pairCodeRequired")).toBool(),
                answer.value(QStringLiteral("pairCodeLocked")).toBool(),
                answer.value(QStringLiteral("pairCodeExpiresAt")).toVariant().toLongLong(),
                answer.value(QStringLiteral("warning")).toString(),
                answer.value(QStringLiteral("error")).toString(),
                answer.value(QStringLiteral("detail")).toString());

            answer[QStringLiteral("helloMac")]=
                SyncDataCrypto::helloMac(r.verifiedSecret, macInput);
        }

        return answer;
    });
}


QString SyncHandshake::lastUnknownDeviceId(void)
{
    return g_unknownId;
}


QString SyncHandshake::lastUnknownDeviceName(void)
{
    return g_unknownName;
}


QString SyncHandshake::lastLocalAddress(void)
{
    return g_lastLocalAddress;
}


void SyncHandshake::clearUnknown(void)
{
    g_unknownId.clear();
    g_unknownName.clear();
}

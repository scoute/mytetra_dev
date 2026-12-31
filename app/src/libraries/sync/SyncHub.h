#ifndef SYNCHUB_H
#define SYNCHUB_H

#include <QObject>
#include <QString>
#include <QSet>

class SyncServer;
class KnowTreeModel;
class AppConfig;
class SyncSidecar;

// Хаб синхронизации: держит HTTP-сервер и отдает локальное состояние.
// Роль TCP-сервера == роль хаба пары в MVP (десктоп слушает всегда).
// Спок забирает манифест, считает план у себя и гоняет блобы;
// хаб параллельно считает план у себя, когда спок присылает свой
// манифест (обе стороны детерминированно согласны: правило одно).
// Бузи-флаг локальной клиентской сессии (fix/429): хаб и клиент живут
// в одном потоке/модели, вложенный QEventLoop доставляет входящий
// /push-note//reset прямо посреди apply или предпросмотра. На время
// сессии data-маршруты хаба отвечают busy, модель не мутирует дважды
class SyncHubBusyGuard
{
public:
    SyncHubBusyGuard(void);
    ~SyncHubBusyGuard(void);
    SyncHubBusyGuard(const SyncHubBusyGuard &)=delete;
    SyncHubBusyGuard &operator=(const SyncHubBusyGuard &)=delete;
};

class SyncHub : public QObject
{
    Q_OBJECT

public:

    explicit SyncHub(KnowTreeModel *model, AppConfig *config,
                     SyncSidecar &sidecar, const QString &tetradir,
                     QObject *parent=nullptr,
                     const QString &pairingPin=QString());
    ~SyncHub(void) override;

    // Слушать порт. false — порт занят
    bool start(quint16 port);
    void stop(void);
    bool isRunning(void) const;
    quint16 port(void) const;

    bool setTls(const QString &certPath, const QString &keyPath,
                QString *error=nullptr);
    void clearTls(void);
    bool tlsEnabled(void) const;
    QString tlsFingerprint(void) const;

    // Мы хаб этой пары (в MVP всегда true на слушающей стороне).
    // Влияет только на разрешение равных mtime при сверке
    void setHub(bool hub);
    bool isHub(void) const;

signals:

    // Хаб принял данные и зафиксировал (/commit): виды не подписаны
    // на applyNote/applyBranch напрямую, поэтому GUI обновляется
    // этим сигналом (очередью, уже после ответа клиенту).
    void hubDataCommitted(void);

private:

    QJsonObject pullNote(const QString &id, const QString &branchId);
    QJsonObject pullBranch(const QString &id);
    QJsonObject applyNote(const QJsonObject &request);
    QJsonObject applyBranch(const QJsonObject &request);
    QJsonObject applyDelete(const QString &id, qint64 deletedAt);

    // Гейт пары (089): маршруты данных обслуживают только спаренного.
    // Без секрета/привязки (сброс, девственный хаб) — отказ not-paired:
    // чужой с улицы даже манифест не прочитает. Hello/ping открыты
    bool dataAllowed(void) const;

    // Идет ли локальная клиентская сессия в этом процессе (fix/429)
    static bool localSessionActive(void);

private:

    SyncServer *server=nullptr;
    KnowTreeModel *model=nullptr;
    AppConfig *config=nullptr;
    SyncSidecar *sidecar=nullptr;
    QString tetradir;
    bool hub=true;

    // Устройства, уже говорившие по _enc в этом процессе: plain
    // от них больше не принимается (fix/370, anti-downgrade)
    QSet<QString> encOnlyDevices;
};

#endif // SYNCHUB_H

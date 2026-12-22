#pragma once
#include <QJsonObject>
#include <QObject>
#include <functional>
#include <memory>

class QLocalServer;
namespace zx {
// One connection per call. The editor dispatches on the GUI thread. Neither
// endpoint accepts a path to a socket or opens an Internet listening port.
class LiveChannel final : public QObject {
    std::unique_ptr<QLocalServer> server;
    QString key;
public:
    using Handler=std::function<QJsonObject(const QJsonObject&)>;
    LiveChannel();
    ~LiveChannel() override;
    void start(Handler handler);
    void stop();
    QString session() const { return key; }
};
QJsonObject liveCall(const QString& session,const QJsonObject& request);
}

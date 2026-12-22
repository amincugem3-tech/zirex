#include "LiveChannel.h"
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QRandomGenerator>
#include <QTimer>
#include <QtEndian>
#include <stdexcept>

namespace zx {
namespace {
constexpr int limit=34*1024*1024;
constexpr int deadlineMs=60000;
QString endpoint(const QString& session){
    const auto name=QCryptographicHash::hash(session.toLatin1(),QCryptographicHash::Sha256);
    return "zerix-live-"+QString::fromLatin1(name.toHex().left(32));
}
QByteArray frame(const QJsonObject& body){
    auto json=QJsonDocument(body).toJson(QJsonDocument::Compact);
    if(json.size()>limit)throw std::runtime_error("Live message too large. Use file mode.");
    const auto size=qToBigEndian(quint32(json.size()));
    return json.prepend(reinterpret_cast<const char*>(&size),sizeof(size));
}
struct Reader {
    QByteArray data;
    quint32 length=0;
    bool receive(QLocalSocket& peer){
        if(!length){
            data+=peer.read(4-data.size());
            if(data.size()<4)return false;
            length=qFromBigEndian<quint32>(data.constData());
            if(length<2||length>limit)throw std::runtime_error("Bad live message length.");
            data.clear();
        }
        data+=peer.read(length-data.size());
        return data.size()==length;
    }
    QJsonObject decode() const {
        auto body=QJsonDocument::fromJson(data);
        if(!body.isObject())throw std::runtime_error("Invalid live message.");
        return body.object();
    }
};
}
LiveChannel::LiveChannel()=default;
LiveChannel::~LiveChannel(){stop();}
void LiveChannel::stop(){
    key.clear();
    if(server)server->close();
    server.reset();
}
void LiveChannel::start(Handler handler){
    stop();
    QByteArray secret;
    for(int i=0;i<4;++i){
        auto word=QRandomGenerator::system()->generate();
        secret.append(reinterpret_cast<const char*>(&word),sizeof(word));
    }
    const QString token=QString::fromLatin1(secret.toHex());
    auto listener=std::make_unique<QLocalServer>();
    listener->setSocketOptions(QLocalServer::UserAccessOption);
    listener->setMaxPendingConnections(4);
    if(!listener->listen(endpoint(token)))
        throw std::runtime_error("Cannot start the local channel. Start a fresh session.");
    auto host=listener.get();
    connect(host,&QLocalServer::newConnection,host,[host,handler,token]{
        while(auto peer=host->nextPendingConnection()){
            // Peers belong to this particular listener, so revocation drops
            // incomplete messages too. Never carry input across sessions.
            peer->setParent(host);
            if(host->findChildren<QLocalSocket*>(QString(),Qt::FindDirectChildrenOnly).size()>4){
                peer->abort();peer->deleteLater();continue;
            }
            peer->setReadBufferSize(256*1024);
            connect(peer,&QLocalSocket::disconnected,peer,&QObject::deleteLater);
            QTimer::singleShot(deadlineMs,peer,[peer]{peer->abort();peer->deleteLater();});
            auto read=[peer,handler,token,reader=Reader{},done=false]() mutable {
                if(done||peer->state()!=QLocalSocket::ConnectedState)return;
                try{
                    if(!reader.receive(*peer))return;
                    done=true;
                    auto request=reader.decode();
                    if(request.take("session").toString()!=token){peer->abort();return;}
                    peer->write(frame(handler(request)));
                }catch(const std::exception& e){
                    done=true;
                    peer->write(frame({{"ok",false},{"error",QString::fromUtf8(e.what()).left(512)}}));
                }
                // The client closes after decoding the full reply. Closing a
                // Windows named pipe here can discard bytes the reader has
                // not consumed yet. The deadline also reaps abandoned peers.
                peer->flush();
            };
            // A just-accepted connection can already have buffered data.
            auto consume=std::make_shared<decltype(read)>(std::move(read));
            connect(peer,&QLocalSocket::readyRead,peer,[consume]{(*consume)();});
            (*consume)();
        }
    });
    server=std::move(listener);key=token;
}
QJsonObject liveCall(const QString& session,const QJsonObject& request){
    QLocalSocket peer;
    peer.connectToServer(endpoint(session));
    if(peer.state()!=QLocalSocket::ConnectedState&&!peer.waitForConnected(10000))
        throw std::runtime_error("Live session unavailable. Check that the editor is open and copy its current configuration.");
    auto body=request;
    body["session"]=session;
    const auto packet=frame(body);
    QDeadlineTimer deadline(deadlineMs);
    const auto lost="Live reply interrupted. Check the current state before retrying a change.";
    if(peer.write(packet)!=packet.size())throw std::runtime_error(lost);
    while(peer.bytesToWrite()){
        if(deadline.hasExpired()||(!peer.waitForBytesWritten(int(deadline.remainingTime()))&&peer.bytesToWrite()))
            throw std::runtime_error(lost);
    }
    Reader reader;
    while(!reader.receive(peer)){
        if(deadline.hasExpired()||!peer.waitForReadyRead(int(deadline.remainingTime()))){
            if(reader.receive(peer))break;
            throw std::runtime_error(lost);
        }
    }
    return reader.decode();
}
}

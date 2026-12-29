#pragma once
#include "adapters/Assembly.h"
#include "adapters/LiveChannel.h"
#include <optional>

class QLabel;
class QPushButton;
class QWidget;
namespace zx {
// Owned by one assembly window. A replaced document always ends the session.
// Every change of geometry (including Undo) gets a new revision.
class LiveSession {
    QWidget* window;
    const Assembly& current;
    const Build& model;
    LiveChannel channel;
    QString root,mode,revision;
    std::optional<Assembly> proposal;
    QWidget* strip;
    QLabel *badge,*details;
    QPushButton *review,*dismiss;
    void updateStrip(const QString& event);
    QJsonObject state() const;
    QJsonObject dispatch(const QJsonObject& request);
public:
    LiveSession(QWidget* parent,const Assembly& data,const Build& build);
    QWidget* banner() const { return strip; }
    void configure();
    QString start(const QString& folder,const QString& access);
    void stop();
    void changed();
    std::function<QJsonObject()> status;
    std::function<QJsonObject(bool)> capture;
    std::function<void(const QJsonObject&)> display;
    std::function<void(Assembly)> apply;
    std::function<void(bool)> history;
    std::function<bool()> ready;
    void selfTest(const QString& folder);
};
}

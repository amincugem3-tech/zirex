#pragma once
#include <QJsonObject>
#include <QString>

class QImage;
class QWidget;
namespace zx {
void showFitWindowDialog(QWidget* parent,const QJsonObject& pair,const QJsonObject& settings);
QImage fitWindowSheet(const QJsonObject& report);
void testFitWindowDialog(const QString& path={},bool sheet=false);
}

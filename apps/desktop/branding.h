#pragma once
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QApplication>
#include <QPalette>

namespace art {
void theme(bool dark = true);
bool isDark();
QIcon icon(QString key);
}

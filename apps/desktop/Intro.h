#pragma once

#include <QString>
#include <functional>

class QMainWindow;
class QMenu;
class QRect;
class QWidget;

namespace zx {
bool reducedMotion();
bool startupIntroEnabled();
// Poll each stage on the GUI thread, in order, until it returns a result.
// If the film is unavailable, no jobs are started and nullptr is returned.
QMainWindow* playStartupIntro(const std::function<bool()>& build,
                              const std::function<QMainWindow*(const QRect&)>& prepare);
void addIntroActions(QMenu* help,QWidget* owner);
void testIntro(const QString& picture={});
}

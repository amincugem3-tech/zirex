#pragma once

#include <QString>
#include <functional>

class QMainWindow;
class QMenu;
class QWidget;

namespace zx {
bool startupIntroEnabled();
// Only called for interactive startup without a document. The optional
// preparation work must leave the GUI event loop free to present the film.
QMainWindow* playStartupIntro(const std::function<void()>& prepare,
                              const std::function<QMainWindow*()>& editor);
void addIntroActions(QMenu* help,QWidget* owner);
void testIntro(const QString& picture={});
}

#pragma once
#include <QWidget>
#include <functional>

class QMenu;
class QAction;

namespace zx {
// Non-modal. No design is constructed until the user chooses a command.
class StudioStart final : public QWidget {
    QWidget* artwork;
    void positionPanel();
    bool eventFilter(QObject*,QEvent*) override;
public:
    StudioStart(QWidget* viewport, QAction* open, QAction* sketch, QAction* importPart, QMenu* examples);
};
}

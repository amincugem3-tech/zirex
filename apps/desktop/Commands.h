#pragma once
#include <QString>

class QMainWindow;
namespace zx {
void findCommand(QMainWindow* host,QString initial={},QString screenshot={});
void testCommands();
}

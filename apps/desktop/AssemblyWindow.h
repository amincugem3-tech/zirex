#pragma once
#include <QString>
class QMainWindow;
namespace zx {
QMainWindow* assemblyWindow(const QString& path={});
void launchPart(const QString& path={});
void testAssemblyWindow();
}

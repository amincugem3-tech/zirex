#pragma once
#include <QString>
class QMainWindow;
namespace zx {
QMainWindow* startupAssemblyWindow();
QMainWindow* assemblyWindow(const QString& path={});
void launchPart(const QString& path={});
void testAssemblyWindow();
int liveFixture(const QString& folder,const QString& mode,const QString& picture={});
}

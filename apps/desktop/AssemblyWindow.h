#pragma once
#include <QString>
class QMainWindow;
namespace zx {
QMainWindow* startupAssemblyWindow();
QMainWindow* assemblyWindow(const QString& path={});
void launchPart(const QString& path={});
void testAssemblyWindow();
void sampleCameraSheet(const QString& path);
int liveFixture(const QString& folder,const QString& mode,const QString& picture={});
}

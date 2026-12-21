#pragma once
#include <QFileInfo>
namespace zx {
// Verify the OS handle rather than relying solely on directory metadata.
bool regularWorkspaceFile(const QFileInfo& entry);
bool snapshotWorkspaceFile(const QFileInfo& entry,const QString& destination);
}

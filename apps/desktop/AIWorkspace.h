#pragma once
#include "adapters/Assembly.h"
#include <optional>

class QWidget;

namespace zx {
// An explicit user choice returns a detached copy of the exact reviewed data.
std::optional<Assembly> aiWorkspace(QWidget* parent,const Assembly& current,const Build& model);
QString liveConfiguration(const QString& folder,const QString& key,bool readOnly);
bool reviewLiveAssembly(QWidget* parent,const Assembly& current,const Build& before,const Assembly& proposal);
void testAIWorkspace(const QString& screenshot={});
}

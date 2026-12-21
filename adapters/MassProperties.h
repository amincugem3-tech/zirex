#pragma once
#include "adapters/Assembly.h"

namespace zx {
// World-space centroids in mm, mass in g and central inertia in g mm².
// Each component has uniform density and contributes independently.
QJsonObject massProperties(const Assembly& assembly, const Build& build);
}

#pragma once
#include "Agent.h"

namespace zx::ai {
enum class FitMode {Scan,Ramp,Window};
void addFits(Registry&);
Json fitFields(FitMode mode);
Json fitStudyFields();
}

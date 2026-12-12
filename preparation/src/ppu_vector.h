#pragma once
#include "ppu_decode.h"

namespace prepare {
// Returns an empty string for instructions outside the vector lowering stage.
QString lowerPpuVector(const PpuInstruction &instruction);
} // namespace prepare

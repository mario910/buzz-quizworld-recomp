#pragma once

#include <string>

namespace buzz_winusb {
using ClaimSlot = int (*)(const std::wstring&);
using ReleaseSlot = void (*)(unsigned);

void start(ClaimSlot claim_slot, ReleaseSlot release_slot);
void stop();
}

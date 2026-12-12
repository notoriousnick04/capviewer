#pragma once

#include <string>
#include <vector>

#include "device.h"

namespace capviewer {

// Stable identity of a capture card. Deliberately excludes /dev/videoN and
// bus_info, both of which change when the card re-enumerates on another port.
struct CardIdentity {
    std::string card;
    std::string driver;
};

CardIdentity identity_of(const DeviceInfo& device);
bool matches_identity(const DeviceInfo& candidate, const CardIdentity& wanted);

// First device matching the identity, or nullptr when the card is absent.
const DeviceInfo* find_matching(const std::vector<DeviceInfo>& devices,
                                const CardIdentity& wanted);

}  // namespace capviewer

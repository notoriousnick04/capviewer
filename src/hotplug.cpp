#include "hotplug.h"

namespace capviewer {

CardIdentity identity_of(const DeviceInfo& device) {
    return CardIdentity{device.card, device.driver};
}

bool matches_identity(const DeviceInfo& candidate, const CardIdentity& wanted) {
    // No identity yet (first connection): accept the first card offered.
    if (wanted.card.empty() && wanted.driver.empty()) {
        return true;
    }
    return candidate.card == wanted.card && candidate.driver == wanted.driver;
}

const DeviceInfo* find_matching(const std::vector<DeviceInfo>& devices,
                                const CardIdentity& wanted) {
    for (const DeviceInfo& device : devices) {
        if (matches_identity(device, wanted)) {
            return &device;
        }
    }
    return nullptr;
}

}  // namespace capviewer

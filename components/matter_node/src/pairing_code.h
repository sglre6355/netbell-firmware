#pragma once

#include <platform/CommissionableDataProvider.h>

#include <array>
#include <cstdint>

#include "core/ports.h"

namespace netbell {

// Matter's pairing code consists of a passcode and a number that tells devices apart, the discriminator.
// Every clock makes up its own at the first start.
class PairingCode : public chip::DeviceLayer::CommissionableDataProvider {
public:
    // Has to come before Wi-Fi and Bluetooth, because the random numbers use the same hardware.
    explicit PairingCode(Storage &storage);

    CHIP_ERROR GetSetupDiscriminator(std::uint16_t &discriminator) override;
    CHIP_ERROR GetSetupPasscode(std::uint32_t &passcode) override;

    // What Matter needs to check a passcode
    CHIP_ERROR GetSpake2pIterationCount(std::uint32_t &count) override;
    CHIP_ERROR GetSpake2pSalt(chip::MutableByteSpan &salt) override;
    CHIP_ERROR GetSpake2pVerifier(chip::MutableByteSpan &verifier, std::size_t &size) override;

    CHIP_ERROR SetSetupDiscriminator(std::uint16_t) override { return CHIP_ERROR_NOT_IMPLEMENTED; }
    CHIP_ERROR SetSetupPasscode(std::uint32_t) override { return CHIP_ERROR_NOT_IMPLEMENTED; }

private:
    std::uint32_t passcode_ = 0;
    std::uint16_t discriminator_ = 0;
    std::array<std::uint8_t, 32> salt_;  // new at every start
};

}  // namespace netbell

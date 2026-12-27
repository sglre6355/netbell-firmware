#include "pairing_code.h"

#include <bootloader_random.h>
#include <crypto/CHIPCryptoPAL.h>
#include <esp_random.h>
#include <setup_payload/SetupPayload.h>

#include <cinttypes>
#include <cstdio>
#include <string>

namespace netbell {
namespace {

const std::string kKey = "pairing_code";

}  // namespace

PairingCode::PairingCode(Storage &storage) {
    bootloader_random_enable();
    esp_fill_random(salt_.data(), salt_.size());

    const std::string stored = storage.load(kKey).value_or("");
    if (std::sscanf(stored.c_str(), "%" SCNu32 " %" SCNu16, &passcode_, &discriminator_) != 2) {
        do {
            passcode_ = esp_random() % (chip::kSetupPINCodeMaximumValue + 1);
        } while (!chip::SetupPayload::IsValidSetupPIN(passcode_));  // not 0, 12345678 and the like
        discriminator_ = esp_random() % (1 << 12);
        storage.save(kKey, std::to_string(passcode_) + " " + std::to_string(discriminator_));
    }
    bootloader_random_disable();
}

CHIP_ERROR PairingCode::GetSetupDiscriminator(std::uint16_t &discriminator) {
    discriminator = discriminator_;
    return CHIP_NO_ERROR;
}

CHIP_ERROR PairingCode::GetSetupPasscode(std::uint32_t &passcode) {
    passcode = passcode_;
    return CHIP_NO_ERROR;
}

CHIP_ERROR PairingCode::GetSpake2pIterationCount(std::uint32_t &count) {
    count = chip::Crypto::kSpake2p_Min_PBKDF_Iterations;
    return CHIP_NO_ERROR;
}

CHIP_ERROR PairingCode::GetSpake2pSalt(chip::MutableByteSpan &salt) {
    return chip::CopySpanToMutableSpan(chip::ByteSpan(salt_.data(), salt_.size()), salt);
}

CHIP_ERROR PairingCode::GetSpake2pVerifier(chip::MutableByteSpan &verifier, std::size_t &size) {
    chip::Crypto::Spake2pVerifier values;
    const chip::ByteSpan salt(salt_.data(), salt_.size());
    ReturnErrorOnFailure(values.Generate(chip::Crypto::kSpake2p_Min_PBKDF_Iterations, salt, passcode_));
    ReturnErrorOnFailure(values.Serialize(verifier));
    size = verifier.size();
    return CHIP_NO_ERROR;
}

}  // namespace netbell

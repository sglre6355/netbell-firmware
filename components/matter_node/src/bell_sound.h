#pragma once

#include <app/clusters/chime-server/ChimeCluster.h>

#include <cstdint>

#include "core_task.h"

namespace netbell {

// The only sound of the chime.
class BellSound : public chip::app::Clusters::ChimeDelegate {
public:
    explicit BellSound(CoreTask &core) : core_(core) {}

private:
    using Status = chip::Protocols::InteractionModel::Status;

    static constexpr std::uint8_t kId = 0;
    static constexpr int kRingSeconds = 5;

    CHIP_ERROR GetChimeIDByIndex(std::uint8_t index, std::uint8_t &id) override {
        if (index > 0) return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;
        id = kId;
        return CHIP_NO_ERROR;
    }

    CHIP_ERROR GetChimeSoundByIndex(std::uint8_t index, std::uint8_t &id, chip::MutableCharSpan &name) override {
        ReturnErrorOnFailure(GetChimeIDByIndex(index, id));
        return chip::CopyCharSpanToMutableCharSpan(chip::CharSpan::fromCharString("ベル"), name);
    }

    Status PlayChimeSound(std::uint8_t) override {
        core_.post([](Core &core) { core.ring(kRingSeconds); });
        return Status::Success;
    }

    CoreTask &core_;
};

}  // namespace netbell

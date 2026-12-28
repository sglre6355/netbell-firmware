#include "i2s_speaker.h"

#include <driver/gpio.h>
#include <driver/i2s_pdm.h>
#include <esp_check.h>
#include <esp_rom_gpio.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <soc/gpio_sig_map.h>

#include <array>
#include <optional>

#include "tones.h"

namespace netbell {
namespace {

constexpr gpio_num_t kPin = GPIO_NUM_16;

constexpr int kBlockMs = 10;
constexpr int kBlockSamples = kSampleRate * kBlockMs / 1000;
constexpr int kDmaBlocks = 3;
constexpr TickType_t kDrainTime = pdMS_TO_TICKS((kDmaBlocks + 1) * kBlockMs) + 1;  // until the DMA is empty

constexpr int kPriority = 8;  // above the display, because drawing takes longer than the DMA lasts
constexpr int kStackSize = 3072;

struct Request {
    std::optional<Sound> sound;  // empty to be silent
    int volume;
};

// A released pin keeps its level, because the amplifier's input has a capacitor.
void connect_pin() { esp_rom_gpio_connect_out_signal(kPin, I2S0O_SD_OUT_IDX, false, false); }
void release_pin() { ESP_ERROR_CHECK(gpio_output_disable(kPin)); }

}  // namespace

I2sSpeaker::I2sSpeaker() : request_(xQueueCreate(1, sizeof(Request))) {
    release_pin();

    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channel.dma_desc_num = kDmaBlocks;
    channel.dma_frame_num = kBlockSamples;
    channel.auto_clear_after_cb = true;  // sends silence when nothing new was written
    ESP_ERROR_CHECK(i2s_new_channel(&channel, &channel_, nullptr));

    i2s_pdm_tx_config_t config = {};
    config.clk_cfg = I2S_PDM_TX_CLK_DAC_DEFAULT_CONFIG(kSampleRate);
    config.slot_cfg = I2S_PDM_TX_SLOT_DAC_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO);
    config.gpio_cfg.clk = GPIO_NUM_NC;
    config.gpio_cfg.dout = GPIO_NUM_NC;  // connect_pin() does it
    config.gpio_cfg.dout2 = GPIO_NUM_NC;
    ESP_ERROR_CHECK(i2s_channel_init_pdm_tx_mode(channel_, &config));
    ESP_ERROR_CHECK(i2s_channel_enable(channel_));

    xTaskCreate([](void *self) { static_cast<I2sSpeaker *>(self)->run(); }, "speaker", kStackSize, this, kPriority,
                nullptr);
}

void I2sSpeaker::play(Sound sound, int volume) {
    const Request request = {sound, volume};
    xQueueOverwrite(request_, &request);
}

void I2sSpeaker::stop() {
    const Request silence = {};
    xQueueOverwrite(request_, &silence);
    vTaskDelay(kDrainTime);
}

void I2sSpeaker::run() {
    while (true) {
        Request request;
        xQueueReceive(request_, &request, portMAX_DELAY);
        if (!request.sound) continue;

        ToneGenerator tones(*request.sound, request.volume);
        std::array<std::int16_t, kBlockSamples> block;
        connect_pin();
        while (uxQueueMessagesWaiting(request_) == 0 && tones.fill(block)) {
            i2s_channel_write(channel_, block.data(), sizeof block, nullptr, portMAX_DELAY);
        }
        vTaskDelay(kDrainTime);  // so that the pin keeps the level of silence, where the next sound starts
        release_pin();
    }
}

}  // namespace netbell

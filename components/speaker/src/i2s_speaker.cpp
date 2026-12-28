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
#include <utility>

#include "tones.h"
#include "volume.h"

namespace netbell {
namespace {

constexpr gpio_num_t kPin = GPIO_NUM_16;

constexpr int kBlockMs = 10;
constexpr int kBlockSamples = kSampleRate * kBlockMs / 1000;
constexpr int kDmaBlocks = 3;
constexpr TickType_t kDrainTime = pdMS_TO_TICKS((kDmaBlocks + 1) * kBlockMs) + 1;  // until the DMA is empty

constexpr int kPriority = 8;  // above the display, because drawing takes longer than the DMA lasts
constexpr int kStackSize = 4096;

// A released pin keeps its level, because the amplifier's input has a capacitor.
void connect_pin() { esp_rom_gpio_connect_out_signal(kPin, I2S0O_SD_OUT_IDX, false, false); }
void release_pin() { ESP_ERROR_CHECK(gpio_output_disable(kPin)); }

}  // namespace

struct I2sSpeaker::Request {
    enum class What { Silence, Sound, File } what = What::Silence;
    Sound sound = {};
    int volume = 0;
    int file = 0;  // the number of the request for a file
};

I2sSpeaker::I2sSpeaker(GetFile get_file)
    : get_file_(std::move(get_file)), request_(xQueueCreate(1, sizeof(Request))) {
    static_assert(kSampleRate == kSoundSampleRate);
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
    playing_file_ = 0;
    send({.what = Request::What::Sound, .sound = sound, .volume = volume});
}

void I2sSpeaker::play_file(int volume) {
    playing_file_ = ++last_file_;
    send({.what = Request::What::File, .volume = volume, .file = last_file_});
}

void I2sSpeaker::send(const Request &request) { xQueueOverwrite(request_, &request); }

void I2sSpeaker::stop() {
    playing_file_ = 0;
    send({});
    vTaskDelay(kDrainTime);
}

void I2sSpeaker::run() {
    while (true) {
        Request request;
        xQueueReceive(request_, &request, portMAX_DELAY);
        if (request.what == Request::What::Sound) {
            ToneGenerator tones(request.sound, request.volume);
            play_until_next_request([&](std::span<std::int16_t> block) { return tones.fill(block); });
        }
        if (request.what != Request::What::File) continue;
        if (const auto file = get_file_()) {
            SoundDecoder decoder(file->blocks());
            play_until_next_request([&](std::span<std::int16_t> block) {
                if (!decoder.fill(block)) return false;
                set_volume(block, request.volume);
                return true;
            });
        }
        int file = request.file;
        playing_file_.compare_exchange_strong(file, 0);  // unless there is a newer request
    }
}

void I2sSpeaker::play_until_next_request(const std::function<bool(std::span<std::int16_t>)> &fill) {
    std::array<std::int16_t, kBlockSamples> block;
    connect_pin();
    while (uxQueueMessagesWaiting(request_) == 0 && fill(block)) {
        i2s_channel_write(channel_, block.data(), sizeof block, nullptr, portMAX_DELAY);
    }
    vTaskDelay(kDrainTime);  // so that the pin keeps the level of silence, where the next sound starts
    release_pin();
}

}  // namespace netbell

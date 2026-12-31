#include "i2s_speaker.h"

#include <driver/gpio.h>
#include <driver/i2s_std.h>
#include <driver/ledc.h>
#include <esp_check.h>
#include <esp_rom_gpio.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <soc/gpio_sig_map.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

#include "pulse_modulator.h"
#include "sample_clock.h"
#include "tones.h"
#include "volume.h"

namespace netbell {
namespace {

// The second pin carries the same signal inverted. It is the LCD's init data line until the LCD is set up.
constexpr gpio_num_t kPin = GPIO_NUM_16;
constexpr gpio_num_t kInvertedPin = GPIO_NUM_1;

// The I2S output only sends the bits of PulseModulator. It sends two slots of 32 bits, one word in each.
// That is 0.2 % too fast.
static_assert(PulseModulator::kBitRate / 32 / PulseModulator::kWordsPerSample / 100 == kSampleRate / 100);

// The DMA holds 4 ms of sound, which takes 20 KB of the internal RAM. Its interrupt comes after each chunk and may
// be late by as much. With only one sample in a chunk, a late one could get lost, and an old sample was repeated.
constexpr int kChunkSamples = 8;
constexpr int kDmaChunks = 8;
constexpr int kDmaSamples = kDmaChunks * kChunkSamples;

// A chunk is free only after the DMA has sent all of it, so the samples start this much later.
constexpr int kHeadStart = kChunkSamples + 4;

// The PWM that moves both pins slowly between low and the level of silence, see ramp()
constexpr ledc_mode_t kRampMode = LEDC_LOW_SPEED_MODE;
constexpr ledc_timer_t kRampTimer = LEDC_TIMER_1;  // the bell motor has the first timer and channel
constexpr ledc_channel_t kRampChannel = LEDC_CHANNEL_1;
constexpr int kRampSignal = LEDC_LS_SIG_OUT0_IDX + static_cast<int>(kRampChannel);
constexpr int kSilentDuty = 128;    // of 256
constexpr int kSamplesPerDuty = 8;  // 64 ms for the whole ramp

constexpr int kFadeSamples = kSampleRate / 200;  // 5 ms

constexpr int kPriority = 8;  // above the display, because drawing takes longer than the DMA lasts
constexpr int kStackSize = 4096;

void connect_pins(int signal, bool opposite) {
    esp_rom_gpio_connect_out_signal(kPin, signal, false, false);
    esp_rom_gpio_connect_out_signal(kInvertedPin, signal, opposite, false);
}

void hold_pins_low() {
    for (const gpio_num_t pin : {kPin, kInvertedPin}) {
        ESP_ERROR_CHECK(gpio_set_level(pin, 0));
        ESP_ERROR_CHECK(gpio_set_direction(pin, GPIO_MODE_OUTPUT));
    }
}

void set_ramp_duty(int duty) {
    ESP_ERROR_CHECK(ledc_set_duty(kRampMode, kRampChannel, duty));
    ESP_ERROR_CHECK(ledc_update_duty(kRampMode, kRampChannel));
}

void start_ramp_pwm() {
    ledc_timer_config_t timer = {};
    timer.speed_mode = kRampMode;
    timer.timer_num = kRampTimer;
    timer.duty_resolution = LEDC_TIMER_8_BIT;
    timer.freq_hz = 312'500;
    timer.clk_cfg = LEDC_AUTO_CLK;
    ESP_ERROR_CHECK(ledc_timer_config(&timer));

    ledc_channel_config_t channel = {};
    channel.speed_mode = kRampMode;
    channel.channel = kRampChannel;
    channel.timer_sel = kRampTimer;
    channel.gpio_num = kPin;
    channel.duty = 0;
    ESP_ERROR_CHECK(ledc_channel_config(&channel));
}

// Both pins get the same voltage here, and the amplifier takes their difference. But their resistors are never
// quite equal, so a sudden step of both would still be a pop.
void ramp(int from, int to, SampleClock &clock) {
    const int step = to > from ? 1 : -1;
    for (int duty = from; duty != to; duty += step) {
        set_ramp_duty(duty + step);
        for (int i = 0; i < kSamplesPerDuty; ++i) clock.wait_for_next();
    }
}

}  // namespace

struct I2sSpeaker::Request {
    enum class What { Silence, Sound, File } what = What::Silence;
    Sound sound = {};
    int volume = 0;
    int file = 0;  // the number of the request for a file
};

I2sSpeaker::I2sSpeaker(GetFile get_file)
    : get_file_(std::move(get_file)), request_(xQueueCreate(1, sizeof(Request))), silent_(xSemaphoreCreateBinary()) {
    ESP_ERROR_CHECK(request_ && silent_ ? ESP_OK : ESP_ERR_NO_MEM);
    static_assert(kSampleRate == kSoundSampleRate);
    start_ramp_pwm();
    hold_pins_low();
    for (const gpio_num_t pin : {kPin, kInvertedPin}) {
        ESP_ERROR_CHECK(gpio_set_pull_mode(pin, GPIO_FLOATING));  // the LCD's init leaves pull-ups on
    }

    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channel.dma_desc_num = kDmaChunks;
    channel.dma_frame_num = kChunkSamples * PulseModulator::kWordsPerSample / 2;
    // After a delay the DMA repeats what it has. Zeros would be a loud pop, because they are not silence here.
    channel.auto_clear_after_cb = false;
    ESP_ERROR_CHECK(i2s_new_channel(&channel, &channel_, nullptr));

    i2s_std_config_t config = {};
    config.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(PulseModulator::kBitRate / 64);
    config.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_128;  // the bit rate divides the 160 MHz of the PLL evenly
    config.slot_cfg = I2S_STD_MSB_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
    config.gpio_cfg.mclk = GPIO_NUM_NC;
    config.gpio_cfg.bclk = GPIO_NUM_NC;
    config.gpio_cfg.ws = GPIO_NUM_NC;
    config.gpio_cfg.dout = GPIO_NUM_NC;  // connect_pins() does it
    config.gpio_cfg.din = GPIO_NUM_NC;
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(channel_, &config));

    const TaskFunction_t entry = [](void *self) { static_cast<I2sSpeaker *>(self)->run(); };
    const bool started = xTaskCreate(entry, "speaker", kStackSize, this, kPriority, nullptr) == pdPASS;
    ESP_ERROR_CHECK(started ? ESP_OK : ESP_ERR_NO_MEM);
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
    // Only the core sends requests. It waits here, so nothing can replace this stop.
    // A fixed delay would slow every ring and still be too short after a slow flash read.
    xSemaphoreTake(silent_, portMAX_DELAY);
}

void I2sSpeaker::run() {
    while (true) {
        Request request;
        xQueueReceive(request_, &request, portMAX_DELAY);
        if (request.what == Request::What::Silence) {
            xSemaphoreGive(silent_);  // the last ramp finished and both pins are low
            continue;
        }
        if (request.what == Request::What::Sound) {
            ToneGenerator tones(request.sound, request.volume);
            play_until_next_request([&](std::span<std::int16_t> block) { return tones.fill(block); });
        }
        if (request.what != Request::What::File) continue;
        if (const auto file = get_file_(); file && uxQueueMessagesWaiting(request_) == 0) {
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

// Every sample is made on its own, at the time it is due. Each time the CPU works, the supply shakes a little,
// and the speaker makes that audible unless it happens too often to hear. With 8 samples at a time it was a tone
// of 2 kHz.
void I2sSpeaker::play_until_next_request(const std::function<bool(std::span<std::int16_t>)> &fill) {
    std::array<std::uint32_t, PulseModulator::kWordsPerSample> words;
    std::array<std::int16_t, 1> sample = {};
    PulseModulator modulator;
    SampleClock clock;

    connect_pins(kRampSignal, false);
    ramp(0, kSilentDuty, clock);

    modulator.fill(sample, words);
    for (int i = 0; i < kDmaSamples; ++i) {
        std::size_t loaded;
        ESP_ERROR_CHECK(i2s_channel_preload_data(channel_, words.data(), sizeof words, &loaded));
    }
    ESP_ERROR_CHECK(i2s_channel_enable(channel_));
    clock.restart(kHeadStart);
    connect_pins(I2S0O_SD_OUT_IDX, true);

    const auto write = [&] {
        clock.wait_for_next();
        modulator.fill(sample, words);
        i2s_channel_write(channel_, words.data(), sizeof words, nullptr, portMAX_DELAY);
    };
    while (uxQueueMessagesWaiting(request_) == 0 && fill(sample)) write();

    // A stop in the middle of a sound would be a pop, too.
    for (int left = kFadeSamples, last = sample[0]; left-- > 0;) {
        sample[0] = static_cast<std::int16_t>(last * left / kFadeSamples);
        write();
    }
    for (int i = 0; i < kDmaSamples + kChunkSamples; ++i) write();  // then the DMA has nothing else left

    connect_pins(kRampSignal, false);
    ESP_ERROR_CHECK(i2s_channel_disable(channel_));
    ramp(kSilentDuty, 0, clock);
    hold_pins_low();
}

}  // namespace netbell

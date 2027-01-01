#include "lcd.h"

#include <driver/gpio.h>
#include <driver/ledc.h>
#include <esp_attr.h>
#include <esp_check.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>
#include <esp_private/gdma_link.h>
#include <esp_rom_sys.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <soc/gpio_struct.h>

#include <cstddef>
#include <cstdint>

#include "init_sequence.h"

namespace {

bool creating_panel = false;

}  // namespace

extern "C" {

esp_err_t __real_gdma_link_mount_buffers(gdma_link_list_handle_t list, int start,
                                         const gdma_buffer_mount_config_t *buffers, std::size_t count, int *end);

// The linker lets the panel driver call this one instead. When an interrupt came too late, the driver sends the
// next picture from a special first line, but does not ask for the interrupt at the end of that line. Then one is
// always missing, and every later picture is disturbed too, see docs/display.md. So this asks for it.
esp_err_t __wrap_gdma_link_mount_buffers(gdma_link_list_handle_t list, int start,
                                         const gdma_buffer_mount_config_t *buffers, std::size_t count, int *end) {
    if (!creating_panel || count != 1) return __real_gdma_link_mount_buffers(list, start, buffers, count, end);
    gdma_buffer_mount_config_t first_line = *buffers;
    first_line.flags.mark_eof = true;
    return __real_gdma_link_mount_buffers(list, start, &first_line, count, end);
}

}  // extern "C"

namespace netbell {
namespace {

constexpr gpio_num_t kInitData = GPIO_NUM_1;
constexpr gpio_num_t kOtherAudioPin = GPIO_NUM_16;
constexpr gpio_num_t kInitClock = GPIO_NUM_2;
constexpr gpio_num_t kInitSelect = GPIO_NUM_42;
constexpr gpio_num_t kBacklightBrightness = GPIO_NUM_6;  // low is the brightest

constexpr ledc_mode_t kBacklightMode = LEDC_LOW_SPEED_MODE;
constexpr ledc_timer_t kBacklightTimer = LEDC_TIMER_2;  // the bell motor and the speaker have the first two
constexpr ledc_channel_t kBacklightChannel = LEDC_CHANNEL_2;
constexpr int kBacklightFrequency = 40'000;  // Hz. Inaudible, and the board's filter smooths it well.
constexpr int kFullBacklightDuty = 1 << 10;

void wait_ms(int ms) { vTaskDelay(pdMS_TO_TICKS(ms) + 1); }

void make_output(gpio_num_t pin, int level) {
    gpio_reset_pin(pin);
    gpio_set_level(pin, level);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
}

// The amplifier plays the difference between the data pin and the other audio pin, so both do the same. They have
// to change in one write, because even 0.2 us between them are audible.
void set_data(bool high) {
    constexpr std::uint32_t kPins = 1u << kInitData | 1u << kOtherAudioPin;
    if (high) {
        GPIO.out_w1ts = kPins;
    } else {
        GPIO.out_w1tc = kPins;
    }
}

// Both pins are high for only a moment, and for as long in each bit, whether it is 0 or 1. So the little that
// still reaches the speaker does not depend on the data. A write takes at least the 10 ns that the LCD needs
// between a change of the data and the clock.
void send_bit(bool bit) {
    static portMUX_TYPE no_interrupts = portMUX_INITIALIZER_UNLOCKED;
    portENTER_CRITICAL(&no_interrupts);
    set_data(bit);
    GPIO.out_w1ts = 1u << kInitClock;  // the LCD reads the bit
    set_data(!bit);
    GPIO.out_w1tc = 1u << kInitClock;
    set_data(false);
    portEXIT_CRITICAL(&no_interrupts);
    esp_rom_delay_us(10);
}

// The init interface needs so few bytes, once, that switching the pins by hand is the shortest way.
void send_bits(bool is_parameter, std::uint8_t byte) {
    const unsigned bits = is_parameter << 8 | byte;
    for (int i = 8; i >= 0; --i) send_bit(bits >> i & 1);
}

void send(const LcdCommand &command) {
    gpio_set_level(kInitSelect, 0);
    send_bits(false, command.code);
    for (int i = 0; i < command.parameter_count; ++i) send_bits(true, command.parameters[i]);
    gpio_set_level(kInitSelect, 1);
    esp_rom_delay_us(1);
    if (command.wait_ms > 0) wait_ms(command.wait_ms);
}

esp_lcd_panel_handle_t start_rgb_output() {
    esp_lcd_rgb_panel_config_t config = {};
    config.clk_src = LCD_CLK_SRC_DEFAULT;
    config.timings.pclk_hz = 18'000'000;
    config.timings.h_res = Lcd::kSize;
    config.timings.v_res = Lcd::kSize;
    config.timings.hsync_pulse_width = 20;
    config.timings.hsync_back_porch = 60;
    config.timings.hsync_front_porch = 60;
    config.timings.vsync_pulse_width = 4;
    config.timings.vsync_back_porch = 20;
    config.timings.vsync_front_porch = 20;
    config.data_width = 16;
    config.in_color_format = LCD_COLOR_FMT_RGB565;
    config.out_color_format = LCD_COLOR_FMT_RGB565;
    config.num_fbs = 2;
    config.bounce_buffer_size_px = Lcd::kSize;  // one line, or the speaker whines, see docs/display.md
    config.hsync_gpio_num = GPIO_NUM_38;
    config.vsync_gpio_num = GPIO_NUM_39;
    config.de_gpio_num = GPIO_NUM_40;
    config.pclk_gpio_num = GPIO_NUM_41;
    config.disp_gpio_num = GPIO_NUM_NC;
    config.flags.fb_in_psram = true;

    // From the lowest bit of a pixel to the highest
    constexpr int kData[] = {
        5, 45, 48, 47, 21,      // B1 to B5
        14, 13, 12, 11, 10, 9,  // G0 to G5
        46, 3, 8, 18, 17,       // R1 to R5
    };
    static_assert(std::size(kData) == 16);
    for (std::size_t i = 0; i < std::size(kData); ++i) {
        config.data_gpio_nums[i] = static_cast<gpio_num_t>(kData[i]);
    }

    esp_lcd_panel_handle_t panel;
    creating_panel = true;
    ESP_ERROR_CHECK(esp_lcd_new_rgb_panel(&config, &panel));
    creating_panel = false;
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    return panel;
}

// Starts with the full brightness
void start_backlight_pwm() {
    ledc_timer_config_t timer = {};
    timer.speed_mode = kBacklightMode;
    timer.timer_num = kBacklightTimer;
    timer.duty_resolution = LEDC_TIMER_10_BIT;
    timer.freq_hz = kBacklightFrequency;
    timer.clk_cfg = LEDC_AUTO_CLK;
    ESP_ERROR_CHECK(ledc_timer_config(&timer));

    ledc_channel_config_t channel = {};
    channel.speed_mode = kBacklightMode;
    channel.channel = kBacklightChannel;
    channel.timer_sel = kBacklightTimer;
    channel.gpio_num = kBacklightBrightness;
    channel.duty = 0;
    ESP_ERROR_CHECK(ledc_channel_config(&channel));
}

// Runs in an interrupt each time a whole picture was sent. From then on the driver takes the new one.
bool IRAM_ATTR on_frame_sent(esp_lcd_panel_handle_t, const esp_lcd_rgb_panel_event_data_t *, void *semaphore) {
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(static_cast<SemaphoreHandle_t>(semaphore), &woken);
    return woken;
}

}  // namespace

Lcd::Lcd(IoExpander &expander) : frame_sent_(xSemaphoreCreateBinary()) {
    ESP_ERROR_CHECK(frame_sent_ ? ESP_OK : ESP_ERR_NO_MEM);
    make_output(kInitSelect, 1);
    make_output(kInitClock, 0);
    make_output(kInitData, 0);
    make_output(kOtherAudioPin, 0);
    expander.set(IoExpander::Pin::LcdReset, false);
    wait_ms(20);
    expander.set(IoExpander::Pin::LcdReset, true);
    wait_ms(120);
    for (const LcdCommand &command : kInitSequence) send(command);
    // The select pin stays high from now on, so the LCD ignores what the motor's PWM does on GPIO2.

    panel_ = start_rgb_output();
    esp_lcd_rgb_panel_event_callbacks_t callbacks = {};
    callbacks.on_frame_buf_complete = on_frame_sent;
    ESP_ERROR_CHECK(esp_lcd_rgb_panel_register_event_callbacks(panel_, &callbacks, frame_sent_));
    void *first;
    void *second;
    ESP_ERROR_CHECK(esp_lcd_rgb_panel_get_frame_buffer(panel_, 2, &first, &second));
    frames_ = {static_cast<std::uint16_t *>(first), static_cast<std::uint16_t *>(second)};
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel_));
    show(frames_[0]);

    start_backlight_pwm();
    expander.set(IoExpander::Pin::BacklightEnable, true);
}

void Lcd::show(const std::uint16_t *frame) {
    const auto frame_sent = static_cast<SemaphoreHandle_t>(frame_sent_);
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_lcd_panel_draw_bitmap(panel_, 0, 0, kSize, kSize, frame));
    xSemaphoreTake(frame_sent, 0);  // from an earlier picture
    xSemaphoreTake(frame_sent, pdMS_TO_TICKS(100));
}

void Lcd::set_brightness(int percent) {
    const int duty = kFullBacklightDuty * (100 - percent) / 100;
    ESP_ERROR_CHECK(ledc_set_duty(kBacklightMode, kBacklightChannel, duty));
    ESP_ERROR_CHECK(ledc_update_duty(kBacklightMode, kBacklightChannel));
}

}  // namespace netbell

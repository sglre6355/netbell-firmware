// Skeleton: links every library that the firmware needs, to check the image size and the RAM.

#include <cJSON.h>
#include <driver/i2c_master.h>
#include <driver/i2s_pdm.h>
#include <driver/ledc.h>
#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <esp_http_server.h>
#include <esp_https_ota.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>
#include <esp_log.h>
#include <esp_matter.h>
#include <esp_matter_providers.h>
#include <esp_netif_sntp.h>
#include <esp_ota_ops.h>
#include <mdns.h>
#include <mqtt_client.h>
#include <nvs_flash.h>

#include <app/clusters/chime-server/ChimeCluster.h>
#include <app/server/Server.h>
#include <platform/CommissionableDataProvider.h>
#include <platform/ESP32/BLEManagerImpl.h>
#include <setup_payload/OnboardingCodesUtil.h>

#include "fonts/fonts.h"

namespace {

const char* TAG = "skeleton";

class Chime : public chip::app::Clusters::ChimeDelegate {
    CHIP_ERROR GetChimeSoundByIndex(uint8_t, uint8_t&, chip::MutableCharSpan&) override {
        return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;
    }
    CHIP_ERROR GetChimeIDByIndex(uint8_t, uint8_t&) override {
        return CHIP_ERROR_PROVIDER_LIST_EXHAUSTED;
    }
    chip::Protocols::InteractionModel::Status PlayChimeSound(uint8_t) override {
        return chip::Protocols::InteractionModel::Status::Success;
    }
};

void report(const char* step) {
    ESP_LOGI(TAG, "%-10s internal %u, largest %u, DMA %u, PSRAM %u", step,
             heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             heap_caps_get_free_size(MALLOC_CAP_DMA), heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

void start_display() {
    esp_lcd_rgb_panel_config_t config = {};
    config.clk_src = LCD_CLK_SRC_DEFAULT;
    config.data_width = 16;
    config.num_fbs = 2;
    config.bounce_buffer_size_px = 480 * 10;
    config.timings.pclk_hz = 18'000'000;
    config.timings.h_res = 480;
    config.timings.v_res = 480;
    config.flags.fb_in_psram = true;
    esp_lcd_panel_handle_t panel;
    ESP_ERROR_CHECK(esp_lcd_new_rgb_panel(&config, &panel));

    lv_init();
    lv_display_t* display = lv_display_create(480, 480);
    void* fb0;
    void* fb1;
    esp_lcd_rgb_panel_get_frame_buffer(panel, 2, &fb0, &fb1);
    lv_display_set_buffers(display, fb0, fb1, 480 * 480 * 2, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display,
                            [](lv_display_t* d, const lv_area_t*, uint8_t*) { lv_display_flush_ready(d); });
    lv_obj_t* label = lv_label_create(lv_screen_active());
    lv_obj_set_style_text_font(label, &font_ja_24, 0);
    lv_label_set_text(label, "目覚まし時計");
    lv_obj_t* big = lv_label_create(lv_screen_active());
    lv_obj_set_style_text_font(big, &font_digits_120, 0);
    lv_obj_set_style_text_font(big, &font_digits_40, LV_STATE_CHECKED);
    lv_obj_t* qr = lv_qrcode_create(lv_screen_active());
    lv_qrcode_update(qr, "MT:", 3);
    lv_obj_t* arc = lv_arc_create(lv_screen_active());
    lv_obj_t* scale = lv_scale_create(lv_screen_active());
    lv_obj_t* line = lv_line_create(lv_screen_active());
    lv_obj_t* bar = lv_bar_create(lv_screen_active());
    lv_obj_align(arc, LV_ALIGN_CENTER, 0, 0);
    lv_obj_align(scale, LV_ALIGN_CENTER, 0, 0);
    lv_obj_align(line, LV_ALIGN_CENTER, 0, 0);
    lv_obj_align(bar, LV_ALIGN_CENTER, 0, 0);
    lv_timer_handler();
}

void start_sound_and_motor() {
    i2s_chan_handle_t tx;
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    ESP_ERROR_CHECK(i2s_new_channel(&channel, &tx, nullptr));
    i2s_pdm_tx_config_t pdm = {
        .clk_cfg = I2S_PDM_TX_CLK_DAC_DEFAULT_CONFIG(48000),
        .slot_cfg = I2S_PDM_TX_SLOT_DAC_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {.clk = GPIO_NUM_NC, .dout = GPIO_NUM_16, .invert_flags = {}},
    };
    ESP_ERROR_CHECK(i2s_channel_init_pdm_tx_mode(tx, &pdm));
    ESP_ERROR_CHECK(i2s_channel_enable(tx));

    ledc_timer_config_t timer = {};
    timer.speed_mode = LEDC_LOW_SPEED_MODE;
    timer.duty_resolution = LEDC_TIMER_10_BIT;
    timer.freq_hz = 500;
    ESP_ERROR_CHECK(ledc_timer_config(&timer));

    i2c_master_bus_handle_t bus;
    i2c_master_bus_config_t i2c = {};
    i2c.sda_io_num = GPIO_NUM_15;
    i2c.scl_io_num = GPIO_NUM_7;
    i2c.clk_source = I2C_CLK_SRC_DEFAULT;
    ESP_ERROR_CHECK(i2c_new_master_bus(&i2c, &bus));
}

void start_network_users() {
    httpd_handle_t server;
    httpd_config_t http = HTTPD_DEFAULT_CONFIG();
    httpd_start(&server, &http);

    esp_mqtt_client_config_t mqtt = {};
    mqtt.broker.address.uri = "mqtts://broker.invalid";
    mqtt.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
    esp_mqtt_client_start(esp_mqtt_client_init(&mqtt));

    esp_http_client_config_t https = {};
    https.url = "https://update.invalid/netbell.bin";
    https.crt_bundle_attach = esp_crt_bundle_attach;
    esp_https_ota_config_t ota = {};
    ota.http_config = &https;
    ESP_LOGI(TAG, "update: %s", esp_err_to_name(esp_https_ota(&ota)));
    esp_ota_mark_app_valid_cancel_rollback();

    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_netif_sntp_init(&sntp);
    mdns_delegate_hostname_add("netbell-test", nullptr);
    cJSON* json = cJSON_Parse("{}");
    cJSON_free(cJSON_PrintUnformatted(json));
    cJSON_Delete(json);
}

void start_matter() {
    static Chime chime;
    esp_matter::node::config_t node_config;
    esp_matter::node_t* node = esp_matter::node::create(&node_config, nullptr, nullptr);
    esp_matter::endpoint::chime::config_t config;
    config.chime.delegate = &chime;
    esp_matter::endpoint::chime::create(node, &config, esp_matter::ENDPOINT_FLAG_NONE, nullptr);
    std::vector<ble_gatt_svc_def> services;
    LogErrorOnFailure(
        chip::DeviceLayer::Internal::BLEMgrImpl().ConfigureExtraServices(services, true));
    ESP_ERROR_CHECK(esp_matter::start(nullptr));
    PrintOnboardingCodes(chip::RendezvousInformationFlags(chip::RendezvousInformationFlag::kBLE));
}

}  // namespace

extern "C" void app_main() {
    report("boot");
    ESP_ERROR_CHECK(nvs_flash_init());
    start_sound_and_motor();
    report("drivers");
    start_display();
    report("display");
    start_matter();
    report("matter");
    start_network_users();
    report("network");
}

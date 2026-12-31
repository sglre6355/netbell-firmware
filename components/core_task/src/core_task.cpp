#include "core_task.h"

#include <esp_check.h>
#include <esp_task_wdt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

namespace netbell {
namespace {

constexpr int kPeriodMs = 20;
constexpr int kPriority = 10;  // above everything of our own, because it stops the bell
constexpr int kStackSize = 8192;

}  // namespace

CoreTask::CoreTask(std::unique_ptr<Core> core, Inputs &inputs) : core_(std::move(core)), inputs_(inputs) {
    const TaskFunction_t entry = [](void *self) { static_cast<CoreTask *>(self)->loop(); };
    const bool started = xTaskCreate(entry, "core", kStackSize, this, kPriority, nullptr) == pdPASS;
    ESP_ERROR_CHECK(started ? ESP_OK : ESP_ERR_NO_MEM);
}

void CoreTask::add_listener(Listener listener) {
    post([this, listener = std::move(listener)](Core &core) {
        listener(core.view());
        listeners_.push_back(listener);
    });
}

void CoreTask::post(Job job) {
    const std::lock_guard lock(mutex_);
    jobs_.push_back(std::move(job));
}

void CoreTask::run(const Job &job) {
    StaticSemaphore_t storage;
    const SemaphoreHandle_t done = xSemaphoreCreateBinaryStatic(&storage);
    post([&](Core &core) {
        job(core);
        xSemaphoreGive(done);
    });
    xSemaphoreTake(done, portMAX_DELAY);
    vSemaphoreDelete(done);
}

void CoreTask::loop() {
    ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
    while (true) {
        core_->tick(inputs_.button_down(), inputs_.switch_on());

        std::vector<Job> jobs;
        {
            const std::lock_guard lock(mutex_);
            jobs.swap(jobs_);
        }
        for (const Job &job : jobs) job(*core_);

        if (core_->take_change()) {
            const View view = core_->view();
            for (const Listener &listener : listeners_) listener(view);
        }

        esp_task_wdt_reset();
        vTaskDelay(pdMS_TO_TICKS(kPeriodMs));  // also after a slow round, or a bouncing button counts twice
    }
}

}  // namespace netbell

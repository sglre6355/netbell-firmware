#pragma once

#include <esp_check.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <utility>

namespace netbell {

// A task that does one job after the other.
class Worker {
public:
    using Job = std::function<void()>;

    Worker(const char *name, int stack_size, int priority) {
        const TaskFunction_t entry = [](void *self) { static_cast<Worker *>(self)->loop(); };
        const bool started = xTaskCreate(entry, name, stack_size, this, priority, nullptr) == pdPASS;
        ESP_ERROR_CHECK(started ? ESP_OK : ESP_ERR_NO_MEM);
    }

    void post(Job job) {
        const std::lock_guard lock(mutex_);
        jobs_.push_back(std::move(job));
        wake_.notify_one();
    }

    std::size_t waiting_jobs() const {
        const std::lock_guard lock(mutex_);
        return jobs_.size();
    }

private:
    [[noreturn]] void loop() {
        while (true) next_job()();
    }

    Job next_job() {
        std::unique_lock lock(mutex_);
        wake_.wait(lock, [this] { return !jobs_.empty(); });
        Job job = std::move(jobs_.front());
        jobs_.pop_front();
        return job;
    }

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Job> jobs_;
};

}  // namespace netbell

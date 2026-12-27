#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

#include "core/core.h"
#include "inputs.h"

namespace netbell {

// The task that owns the core. Everything else reaches the core through it. The task watchdog guards
// it, because it is also the one that stops the bell.
class CoreTask {
public:
    using Job = std::function<void(Core &)>;
    using Listener = std::function<void(const View &)>;

    CoreTask(std::unique_ptr<Core> core, Inputs &inputs);

    // The listener gets the view now and after every change. It runs in the core's task, so it must not
    // block.
    void add_listener(Listener listener);

    // Hands over a job. Any task may do so.
    void post(Job job);

    // The same, but waits for the job and returns its result. Not from the core's own task.
    void run(const Job &job);
    template <class Function>
    auto ask(Function function) {
        std::optional<std::invoke_result_t<Function, Core &>> result;
        run([&](Core &core) { result.emplace(function(core)); });
        return *std::move(result);
    }

private:
    [[noreturn]] void loop();

    const std::unique_ptr<Core> core_;
    Inputs &inputs_;
    std::vector<Listener> listeners_;

    std::mutex mutex_;  // for jobs_
    std::vector<Job> jobs_;
};

}  // namespace netbell

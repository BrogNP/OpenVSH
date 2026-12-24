#pragma once

#include "paf/export.h"

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace paf {

// PAF's default job queue: work runs in order on one worker thread, and each
// completion then runs on the main thread. vsh.elf: paf::Job_Start.
class PAF_API JobQueue {
public:
    using Function = std::function<void()>;

    JobQueue();
    ~JobQueue();  // finishes the running job and drops the rest
    JobQueue(const JobQueue&) = delete;
    JobQueue& operator=(const JobQueue&) = delete;

    // Either function may be empty.
    void Start(Function work, Function done);

    // Runs waiting completions. Call once per frame from the main thread.
    void Dispatch();

private:
    struct Job {
        Function work;
        Function done;
    };
    void Run(std::stop_token stop);

    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::deque<Job> pending_;
    std::deque<Function> completed_;
    std::jthread worker_;
};

}  // namespace paf

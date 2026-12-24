#include "paf/job.h"

#include <utility>

namespace paf {

JobQueue::JobQueue() : worker_([this](std::stop_token stop) { Run(stop); }) {}

JobQueue::~JobQueue() {
    worker_.request_stop();
    worker_.join();
}

void JobQueue::Start(Function work, Function done) {
    {
        const std::lock_guard lock(mutex_);
        pending_.push_back({std::move(work), std::move(done)});
    }
    wake_.notify_one();
}

void JobQueue::Dispatch() {
    std::deque<Function> ready;
    {
        const std::lock_guard lock(mutex_);
        ready.swap(completed_);
    }
    for (const Function& done : ready) done();
}

void JobQueue::Run(std::stop_token stop) {
    while (true) {
        Job job;
        {
            std::unique_lock lock(mutex_);
            if (!wake_.wait(lock, stop, [this] { return !pending_.empty(); })) return;
            if (stop.stop_requested()) return;
            job = std::move(pending_.front());
            pending_.pop_front();
        }
        if (job.work) job.work();
        if (job.done) {
            const std::lock_guard lock(mutex_);
            completed_.push_back(std::move(job.done));
        }
    }
}

}  // namespace paf

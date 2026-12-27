// SPDX-License-Identifier: GPL-3.0-or-later
//
// One thread kept for jobs handed to it one after another, for work done again and again away from the frame
// (posing people many times a second) that would otherwise start a thread each time.
#pragma once

#include <condition_variable>
#include <deque>
#include <future>
#include <mutex>
#include <thread>
#include <type_traits>
#include <utility>

namespace rct3::core
{

    class JobThread
    {
    public:
        JobThread();
        /// Finishes the jobs handed over, then stops.
        ~JobThread();
        JobThread(const JobThread&) = delete;
        JobThread& operator=(const JobThread&) = delete;

        /// Runs `job` on the thread after those handed over before it; the future gives its result.
        template<typename Job> std::future<std::invoke_result_t<Job&>> run(Job job)
        {
            std::packaged_task<std::invoke_result_t<Job&>()> task(std::move(job));
            auto result = task.get_future();
            {
                const std::scoped_lock lock(mutex_);
                jobs_.emplace_back([task = std::move(task)]() mutable { task(); });
            }
            wake_.notify_one();
            return result;
        }

    private:
        void work();

        std::mutex mutex_;
        std::condition_variable wake_;
        // packaged_task, not std::move_only_function: libc++ (Windows) has none yet.
        std::deque<std::packaged_task<void()>> jobs_;
        bool stopping_ = false;
        std::jthread thread_; ///< Last, so it starts once the rest is ready and is joined before they go
    };

} // namespace rct3::core

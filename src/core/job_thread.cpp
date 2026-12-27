// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/job_thread.hpp"

namespace rct3::core
{

    JobThread::JobThread()
        : thread_([this] { work(); })
    {
    }

    JobThread::~JobThread()
    {
        {
            const std::scoped_lock lock(mutex_);
            stopping_ = true;
        }
        wake_.notify_one();
        thread_.join(); // While the mutex and the jobs it reads still exist
    }

    void JobThread::work()
    {
        for (;;)
        {
            std::move_only_function<void()> job;
            {
                std::unique_lock lock(mutex_);
                wake_.wait(lock, [&] { return stopping_ || !jobs_.empty(); });
                if (jobs_.empty())
                    return;
                job = std::move(jobs_.front());
                jobs_.pop_front();
            }
            job();
        }
    }

} // namespace rct3::core

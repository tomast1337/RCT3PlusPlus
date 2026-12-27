// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/job_thread.hpp"

#include "core/types.hpp"

#include <cstdint>
#include <doctest/doctest.h>
#include <future>
#include <thread>
#include <vector>

TEST_CASE("a job thread runs its jobs in the order handed over, on one thread that is not the caller's")
{
    std::vector<i32> order;
    std::future<std::thread::id> first;
    std::future<std::thread::id> second;
    {
        rct3::core::JobThread jobs;
        first = jobs.run([&] {
            order.push_back(1);
            return std::this_thread::get_id();
        });
        second = jobs.run([&] {
            order.push_back(2);
            return std::this_thread::get_id();
        });
        // Left running when the thread goes: it still runs.
        (void)jobs.run([&] { order.push_back(3); });
    }
    const std::thread::id ran_on = first.get();
    CHECK(ran_on != std::this_thread::get_id());
    CHECK(second.get() == ran_on);
    CHECK(order == std::vector<i32> { 1, 2, 3 });
}

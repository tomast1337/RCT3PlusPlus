// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/types.hpp"
#include "profiling/profiler.hpp"

#include <algorithm>
#include <cstdint>
#include <doctest/doctest.h>
#include <stdexcept>
#include <string>
#include <thread>

namespace prof = rct3::profiling;

namespace
{

    struct Fresh
    {
        Fresh()
        {
            prof::set_enabled(true);
            prof::reset();
            prof::register_thread("Test");
        }
        ~Fresh()
        {
            prof::unregister_thread();
        }
    };

    const prof::ScopeStats* find(const std::vector<prof::ScopeStats>* all, const std::string* name)
    {
        const auto it = std::ranges::find(*all, *name, &prof::ScopeStats::name);
        return it == all->end() ? nullptr : &*it;
    }

} // namespace

TEST_CASE("profiler: nested lambda sections build slash separated paths")
{
    Fresh fresh;
    const i32 value = prof::section("Render", [] { return prof::section("Entities", [] { return 42; }); });
    CHECK(value == 42);

    const auto all = prof::stats();
    REQUIRE(all.size() == 2);
    const auto text = std::string("[Test] Render");
    CHECK(find(&all, &text) != nullptr);
    const auto entities_name = std::string("[Test] Render/Entities");
    const auto* entities = find(&all, &entities_name);
    REQUIRE(entities != nullptr);
    CHECK(entities->last >= 0.0);
}

TEST_CASE("profiler: scope ends when the body throws")
{
    Fresh fresh;
    CHECK_THROWS_AS(prof::section("Load", [] { throw std::runtime_error("x"); }), std::runtime_error);
    // The stack unwound, so the next section is a root again.
    prof::section("After", [] { });
    const auto all = prof::stats();
    const auto text = std::string("[Test] Load");
    CHECK(find(&all, &text) != nullptr);
    const auto after_name = std::string("[Test] After");
    CHECK(find(&all, &after_name) != nullptr);
    const auto after_load_name = std::string("[Test] Load/After");
    CHECK(find(&all, &after_load_name) == nullptr);
}

TEST_CASE("profiler: unregistered thread and disabled profiler record nothing")
{
    Fresh fresh;
    prof::set_enabled(false);
    prof::section("Off", [] { });
    prof::record("Off", 1.0);
    CHECK(prof::stats().empty());
    prof::set_enabled(true);

    std::thread other([] { prof::section("Other", [] { }); });
    other.join();
    CHECK(prof::stats().empty());
}

TEST_CASE("profiler: record, history and percentiles")
{
    Fresh fresh;
    for (i32 i = 1; i <= 100; ++i)
    {
        prof::record("Frame", static_cast<f64>(i));
        prof::capture_frame();
    }
    const auto all = prof::stats();
    const auto text = std::string("[Test] Frame");
    const auto* frame = find(&all, &text);
    REQUIRE(frame != nullptr);
    CHECK(frame->samples == 100);
    CHECK(frame->last == 100.0);
    CHECK(frame->p50 == 50.0);
    CHECK(frame->p95 == 95.0);
    CHECK(frame->period_max == 100.0);
    REQUIRE(frame->history.size() == 100);
    CHECK(frame->history.front() == 1.0);
    CHECK(frame->history.back() == 100.0);
}

TEST_CASE("profiler: history is a ring of the latest samples")
{
    Fresh fresh;
    for (usize i = 0; i < prof::kHistoryLength + 10; ++i)
    {
        prof::record("Ring", static_cast<f64>(i));
        prof::capture_frame();
    }
    const auto all = prof::stats();
    const auto text = std::string("[Test] Ring");
    const auto* ring = find(&all, &text);
    REQUIRE(ring != nullptr);
    REQUIRE(ring->history.size() == prof::kHistoryLength);
    CHECK(ring->history.front() == 10.0);
}

TEST_CASE("profiler: period maximum rolls after one second")
{
    Fresh fresh;
    prof::record("Spike", 9.0);
    prof::update(0.5);
    prof::record("Spike", 1.0);
    prof::update(0.6); // rolls: previous = 9, current = 0
    prof::record("Spike", 2.0);
    const auto all = prof::stats();
    const auto text = std::string("[Test] Spike");
    const auto* spike = find(&all, &text);
    REQUIRE(spike != nullptr);
    CHECK(spike->period_max == 9.0);
    prof::update(1.0); // rolls again: previous = 2
    const auto again = prof::stats();
    const auto spike_name = std::string("[Test] Spike");
    CHECK(find(&again, &spike_name)->period_max == 2.0);
}

TEST_CASE("profiler: tsv snapshot has a header and one row per scope")
{
    Fresh fresh;
    prof::record("A", 1.5);
    prof::capture_frame();
    const std::string text = prof::tsv_snapshot();
    CHECK(text.starts_with("scope\tsamples\tlastMs\taverageMs\tp50Ms\tp95Ms\tperiodMaxMs\n"));
    CHECK(text.find("[Test] A\t1\t1.500000\t1.500000\t1.500000\t1.500000\t1.500000\n") != std::string::npos);
}

TEST_CASE("profiler: a scope's total and calls cover every frame, past the history's length")
{
    Fresh fresh;
    for (usize frame = 0; frame < prof::kHistoryLength * 2; ++frame)
    {
        prof::record("Step", frame < prof::kHistoryLength ? 3.0 : 1.0);
        prof::capture_frame();
    }
    const auto all = prof::stats();
    const auto name = std::string("[Test] Step");
    const auto* step = find(&all, &name);
    REQUIRE(step != nullptr);
    CHECK(step->calls == prof::kHistoryLength * 2);
    CHECK(step->total == doctest::Approx(4.0 * static_cast<f64>(prof::kHistoryLength)));
    CHECK(step->p50 == doctest::Approx(1.0)); // The history holds the last frames alone
}

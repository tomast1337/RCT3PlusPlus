// SPDX-License-Identifier: GPL-3.0-or-later
#include "particles/simulation.hpp"

#include "core/types.hpp"
#include "particles/library.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <doctest/doctest.h>

using namespace rct3::particles;
using rct3::random::RandomStream;
using rct3::random::Seed;
using rct3::random::stream;

namespace
{

    /// One emitter sending `count` particles of `life` seconds evenly over a one-second effect.
    Effect steady(i32 count, f32 life)
    {
        Effect e;
        e.roots = { 0 };
        e.emitters = { Emitter { .count = count, .particle = 0 } };
        e.particles = { Particle { .lifetime = life } };
        return e;
    }

    auto seeded()
    {
        return stream(Seed { 7 }, RandomStream::Particles);
    }

    /// `seconds` of time in frames of a tenth, as the park would call it.
    void run_for(EffectRun* run, f32 seconds)
    {
        for (i32 i = 0; i < static_cast<i32>(seconds * 10 + 0.5f); ++i)
            run->advance(0.1f);
    }

} // namespace

TEST_CASE("an emitter spreads its particles over its share of the owner's life")
{
    const Effect e = steady(10, 5);
    EffectRun run(&e, seeded(), false, 64);
    run.advance(0.2f);
    run.advance(0.2f);
    run.advance(0.1f);
    CHECK(run.particles().count() == 5);
    for (i32 i = 0; i < 10; ++i)
        run.advance(0.1f);
    CHECK(run.particles().count() == 10);
    CHECK_FALSE(run.finished());
    for (i32 i = 0; i < 40; ++i)
        run.advance(0.2f);
    CHECK(run.finished());
}

TEST_CASE("a looping run starts its effect again")
{
    const Effect e = steady(4, 0.5f);
    EffectRun run(&e, seeded(), true, 64);
    usize most = 0;
    for (i32 i = 0; i < 100; ++i)
    {
        run.advance(0.05f);
        most = std::max(most, run.particles().count());
    }
    CHECK_FALSE(run.finished());
    CHECK(most >= 2);
    CHECK(most <= 3);
}

TEST_CASE("the same seed gives the same particles")
{
    Effect e = steady(20, 2);
    e.emitters[0].speed_random = 3;
    e.emitters[0].position_random = 1;
    EffectRun a(&e, seeded(), false, 64);
    EffectRun b(&e, seeded(), false, 64);
    a.advance(0.25f);
    a.advance(0.25f);
    b.advance(0.25f);
    b.advance(0.25f);
    REQUIRE(a.particles().count() == b.particles().count());
    for (usize i = 0; i < a.particles().count(); ++i)
        CHECK(a.particles().position[i] == b.particles().position[i]);
}

TEST_CASE("particles fall with gravity, head along the run's up and slow with drag")
{
    Effect e = steady(1, 5);
    e.emitters[0].end = 0; // All at once, at the start
    e.emitters[0].speed = 2;
    e.particles[0].gravity = 1;
    EffectRun run(&e, seeded(), false, 8);
    run.place({ 10, 0, 0 }, glm::mat3(glm::vec3(0, 1, 0), glm::vec3(-1, 0, 0), glm::vec3(0, 0, 1))); // Up is -x
    run_for(&run, 1);
    REQUIRE(run.particles().count() == 1);
    const glm::vec3 v = run.particles().velocity[0];
    CHECK(v.x == doctest::Approx(-2));
    CHECK(v.y == doctest::Approx(-9.81).epsilon(0.02));
    CHECK(run.particles().position[0].x == doctest::Approx(8).epsilon(0.02));

    e.particles[0].gravity = 0;
    e.particles[0].drag = 1;
    EffectRun slowed(&e, seeded(), false, 8);
    run_for(&slowed, 1);
    CHECK(glm::length(slowed.particles().velocity[0]) == doctest::Approx(2 * 0.3679).epsilon(0.02));
}

TEST_CASE("a scaled run is the same effect smaller, in the same time")
{
    Effect e = steady(10, 5);
    e.emitters[0].end = 0; // All at once, at the start
    e.emitters[0].speed = 4;
    e.emitters[0].speed_circle = 2;
    e.emitters[0].position_circle = 1;
    e.particles[0].gravity = 1;
    EffectRun whole(&e, seeded(), false, 16);
    EffectRun small(&e, seeded(), false, 16, 1, 0.25f);
    whole.place({ 3, 1, 0 });
    small.place({ 3, 1, 0 });
    run_for(&whole, 1);
    run_for(&small, 1);
    REQUIRE(whole.particles().count() == 10);
    REQUIRE(small.particles().count() == 10);
    for (usize i = 0; i < 10; ++i)
    {
        const glm::vec3 far = whole.particles().position[i] - glm::vec3(3, 1, 0);
        const glm::vec3 near = small.particles().position[i] - glm::vec3(3, 1, 0);
        CHECK(near.x == doctest::Approx(far.x * 0.25f).epsilon(0.001));
        CHECK(near.y == doctest::Approx(far.y * 0.25f).epsilon(0.001));
        CHECK(near.z == doctest::Approx(far.z * 0.25f).epsilon(0.001));
    }
}

TEST_CASE("a particle's own emitters send theirs from where it is")
{
    Effect e = steady(1, 2);
    e.emitters[0].end = 0;
    e.emitters[0].speed = 1;
    e.emitters.push_back(Emitter { .start = 0.5f, .end = 0.5f, .count = 3, .particle = 1 });
    e.particles[0].emitters = { 1 };
    e.particles.push_back(Particle { .lifetime = 0.5f });
    EffectRun run(&e, seeded(), false, 16);
    run_for(&run, 1.1f);
    REQUIRE(run.particles().count() == 4);
    CHECK(std::ranges::count(run.particles().kind, 1u) == 3);
    for (const glm::vec3 p : run.particles().position)
        CHECK(p.y == doctest::Approx(1).epsilon(0.05));
}

TEST_CASE("a full pool takes no more, and carried particles follow the run")
{
    Effect e = steady(50, 5);
    e.emitters[0].relative = true;
    EffectRun run(&e, seeded(), false, 8);
    run.advance(0.25f);
    run.advance(0.25f);
    run.advance(0.25f);
    run.advance(0.25f);
    CHECK(run.particles().count() == 8);
    run.place({ 0, 0, 3 });
    for (const glm::vec3 p : run.particles().position)
        CHECK(p.z == doctest::Approx(3));
}

TEST_CASE("a particle's look follows its curves, size and the effect's tint")
{
    Effect e = steady(1, 2);
    e.tint = { 0.5f, 1, 1, 1 };
    Particle& kind = e.particles[0];
    kind.start_size = 1;
    kind.end_size = 3;
    kind.colour[3] = Curve { .times = { 0, 1 }, .values = { 1, 0 } };
    const ParticleArrays p { .age = { 0.5f }, .life = { 2 }, .scale = { 0.5f }, .kind = { 0 } };
    Look l = look(&e, &p, 0);
    CHECK(l.size == doctest::Approx(0.75));
    CHECK(l.colour.a == doctest::Approx(0.75));
    CHECK(l.colour.r == doctest::Approx(1));
    kind.tinted = true;
    l = look(&e, &p, 0);
    CHECK(l.colour.r == doctest::Approx(0.5));
}

TEST_CASE("a stretched particle is drawn longer along its motion, by its speed")
{
    Effect e = steady(1, 2);
    const ParticleArrays p { .velocity = { { 0, -4, 2 } }, .age = { 0.5f }, .life = { 2 }, .scale = { 1 }, .kind = { 0 } };
    CHECK(look(&e, &p, 0).stretch == glm::vec3(0.0f));
    e.particles[0].stretch = 0.25f;
    CHECK(look(&e, &p, 0).stretch == glm::vec3(0, -1, 0.5f));
}

TEST_CASE("a sprite runs through its frames, or keeps the one a particle picks")
{
    rct3::particles::Sprite sprite { .frames = { { }, { }, { }, { } }, .animated = true, .loop_time = 2 };
    CHECK(sprite.frame(0, 0.9f) == 0);
    CHECK(sprite.frame(1.1f, 0) == 2);
    CHECK(sprite.frame(4.6f, 0) == 1); // Round again
    sprite.animated = false;
    CHECK(sprite.frame(1.1f, 0.9f) == 3);
    CHECK(rct3::particles::Sprite { }.frame(1, 1) == 0);
}

TEST_CASE("a shell rises from its tube and is heard launching there and bursting where it bursts")
{
    // An effect sending one shell up its tube at 30 a second, which bursts into a bang at the end of its second.
    Effect e = steady(1, 1);
    e.sound = "launch";
    e.emitters[0].end = 0;
    e.emitters[0].speed = 30;
    e.emitters.push_back(Emitter { .start = 1, .end = 1, .count = 1, .particle = 1 });
    e.particles[0].emitters = { 1 };
    e.particles.push_back(Particle { .lifetime = 0.5f, .sound = "bang" });
    EffectRun run(&e, seeded(), false, 8);
    run.place({ 5, 2, 0 });
    run_for(&run, 0.5f);
    REQUIRE(run.sounds().size() == 1);
    CHECK_FALSE(run.sounds()[0].particle);
    CHECK(run.sounds()[0].position == glm::vec3(5, 2, 0));
    REQUIRE(run.particles().count() == 1);
    CHECK(run.particles().position[0].y == doctest::Approx(2 + 15).epsilon(0.05));
    run.forget_sounds();
    run_for(&run, 0.7f);
    REQUIRE(run.sounds().size() == 1);
    CHECK(run.sounds()[0].particle == 1u);
    CHECK(run.sounds()[0].position.y == doctest::Approx(2 + 30).epsilon(0.05));
    CHECK(run.sounds()[0].position.x == doctest::Approx(5));
}

TEST_CASE("a burst's sparks glow brightest as it bursts, fading with them to nothing")
{
    // 600 red sparks at once, fading out over their two-second life, beside 100 smoke puffs that never glow.
    Effect e;
    e.roots = { 0, 1 };
    e.emitters = { Emitter { .end = 0, .count = 600, .speed_random = 5, .particle = 0 }, Emitter { .end = 0, .count = 100, .particle = 1 } };
    Particle spark { .lifetime = 2 };
    spark.colour = { Curve { .times = { 0, 1 }, .values = { 1, 0 } }, Curve { .times = { 0 }, .values = { 0 } }, Curve { .times = { 0 }, .values = { 0 } }, Curve { } };
    e.particles = { spark, Particle { .lifetime = 2 } };
    const Sprite added { .frames = { { 0, 0, 1, 1 } } };
    const Sprite mixed { .frames = { { 0, 0, 1, 1 } }, .blended = true };
    const std::array<const Sprite*, 2> sprites { &added, &mixed };
    EffectRun run(&e, seeded(), false, 1024);
    run.place({ 0, 40, 0 });

    run_for(&run, 0.1f);
    const Glow burst = glow(&e, &run.particles(), sprites);
    CHECK(burst.colour.r == doctest::Approx(600 * 0.95f).epsilon(0.1));
    CHECK(burst.colour.g == 0);
    CHECK(burst.position.y == doctest::Approx(40).epsilon(0.1));
    run_for(&run, 1);
    const Glow later = glow(&e, &run.particles(), sprites);
    CHECK(later.colour.r < burst.colour.r * 0.6f);
    CHECK(later.colour.r > 0);
    run_for(&run, 1.5f);
    CHECK(glow(&e, &run.particles(), sprites).colour == glm::vec3(0));
}

TEST_CASE("an emitter owing more particles than a full pool holds ends its step")
{
    // Past 2 to the 24th, counting one more in a float no longer moves the count on.
    const Effect e = steady(1 << 30, 5);
    EffectRun run(&e, seeded(), false, 16);
    run.advance(0.5f);
    CHECK(run.particles().count() == 16);
}

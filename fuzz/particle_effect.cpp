// SPDX-License-Identifier: GPL-3.0-or-later
//
// libFuzzer target: read_effect must return an effect or an error for any input, never crash, read out of
// bounds or trip a sanitizer, and every index in an effect it returns must be in range; a few steps of a run of
// it must end. Run with `./nob fuzz particle_effect`.
#include "core/types.hpp"
#include "particles/effect.hpp"
#include "particles/simulation.hpp"
#include "random/generator.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) // c-api
{
    const auto effect = rct3::particles::read_effect(std::as_bytes(std::span(data, size)));
    if (!effect)
        return 0;
    for (const usize r : effect->roots)
        if (r >= effect->emitters.size())
            std::abort();
    for (const auto& e : effect->emitters)
        if (e.particle && *e.particle >= effect->particles.size())
            std::abort();
    for (const auto& p : effect->particles)
        for (const usize e : p.emitters)
            if (e >= effect->emitters.size())
                std::abort();
    rct3::particles::EffectRun run(&*effect, rct3::random::stream(rct3::random::Seed { 1 }, rct3::random::RandomStream::Particles), false, 64);
    for (i32 i = 0; i < 4; ++i)
        run.advance(0.25f);
    return 0;
}

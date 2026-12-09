// SPDX-License-Identifier: GPL-3.0-or-later
#include "simulation/actions/queue.hpp"

#include "simulation/park/finance.hpp"
#include "simulation/park/messages.hpp"

#include <utility>

namespace rct3::simulation::actions
{

    void ask(ActionQueue* queue, const SimWorld* world, Action action)
    {
        queue->waiting.push_back({ .tick = world->tick, .action = std::move(action) });
    }

    void apply_due(ActionQueue* queue, World* world)
    {
        const auto due = [&](const ActionQueue::Queued& q) { return q.tick <= world->sim.tick; };
        for (const ActionQueue::Queued& q : queue->waiting)
            if (due(q))
                if (const Outcome done = actions::apply(world, &q.action); !done)
                {
                    const Refusal& why = done.error();
                    if (why.told.empty() && why == Refusal::CannotAfford)
                        park::cannot_pay(&world->park);
                    else if (!why.told.empty() && why.shown == Refusal::Shown::Message)
                        park::post(&world->park.messages, park::ParkMessage { .text_key = why.told });
                    else if (!why.told.empty())
                        (why.shown == Refusal::Shown::Box ? queue->boxed : queue->told).push_back(why.told);
                }
        std::erase_if(queue->waiting, due);
    }

} // namespace rct3::simulation::actions

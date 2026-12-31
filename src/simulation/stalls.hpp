// SPDX-License-Identifier: GPL-3.0-or-later
//
// Stalls: shops and facilities, what each sells or does for its guests, and the step that wears them down
// with time. The components here, and that step.
#pragma once

#include "core/types.hpp"
#include "math/glm.hpp"
#include "profiling/profiler.hpp"
#include "units/units.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace rct3::simulation
{

    struct SimWorld;

    /// What a shop sells, or what a facility does for its guests.
    enum class Product : u8
    {
        Drink,
        Food,
        Toilet,      ///< Relieves the bladder
        CashMachine, ///< Gives the guest more cash
        FirstAid,    ///< Settles a sick guest's stomach
        Umbrella,    ///< Keeps the rain off
        Map,         ///< A park map: its party goes for rides more often
        Souvenir,    ///< A hat, a balloon, a T-shirt or the like, kept
        SunCream,    ///< Slows burning in the sun
    };

    /// Whether a shop's food or drink is cold (ice cream, a slush), hot (coffee, soup) or neither.
    enum class Serve : u8
    {
        Any,
        Cold, ///< Cools a guest down; wanted most on hot days
        Hot,  ///< Wanted most on cold days
    };

    /// One thing a stall sells.
    struct Ware
    {
        Product product = Product::Drink;
        Serve serve = Serve::Any;
        units::Money price { };
        std::string symbol { }; ///< Of the item a guest carries away, as `Burger:cid`; empty when not known
        /// How much hunger and thirst it takes away, without its extras; below 0 it adds to one, as a burger does to
        /// thirst. None when not known.
        std::optional<std::array<f32, 2>> effects { };
        u8 extras = 0; ///< How many extras (toppings, sauces, ice) its item can take
        u8 topped = 0; ///< How many of those go on it
        /// What those add to how much it feeds, quenches and sickens, each by how much of it goes on.
        std::array<f32, 3> topping { };
        units::Money cost { }; ///< Of its stock, with the extras going on, to the park for each one sold
        /// Most a guest pays for it, with those extras, in mild weather, the cold and the heat; none when not known.
        std::array<units::Money, 3> worth { };
        f32 spf = 1;          ///< Of sun cream, how many times slower it makes its wearer burn
        bool balloon = false; ///< A balloon, which its buyer holds on a string (balloons.hpp)
        u8 colour = 0;        ///< Its first colour as the stall sets it: a plain balloon's
    };

    struct Shop
    {
        Product product = Product::Drink; ///< What it is visited for: its first ware's
        Serve serve = Serve::Any;
        /// From the middle of its entrance tile towards the stall, along x and z, one long; buyers stand at
        /// its counter that way. Zero when not known: they stand in the tile's middle.
        glm::vec2 counter { 0.0f };
        std::vector<Ware> menu { }; ///< Its food, drink, umbrellas and souvenirs; empty: one ware of `product` at its attraction's price
    };

    /// One tick of the stalls and cash machines: while open they wear, and break down, closing until a mechanic
    /// mends them. Times the phase on `phase`.
    void step_stalls(SimWorld* world, std::optional<profiling::Scope>* phase);

} // namespace rct3::simulation

#pragma once

#include <array>
#include <string>
#include <string_view>

namespace shleif
{
    enum class Style { Silver, Ember, Rime };

    struct Effect {
        const char *name, *vapor, *flecks;
        float innerNormal, innerPower;
        float vaporLift, fleckLift, fleckSpeed, fleckSize, fleckSpin, vaporLife, fleckLife;
    };

    inline constexpr std::array effects{
        Effect{"Silver","Smoke","Filing",       .40f,.22f, 15.f,-58.f, 1.f,1.f,1.f,1.f,1.f},
        Effect{"Ember","Heat","Cinder",         .32f,.16f, 48.f, 23.f, 1.20f,.90f,.58f,1.08f,1.32f},
        Effect{"Rime","FrostMist","IceShard",   .48f,.28f,  4.f,-93.f,  .83f,1.38f,1.75f,1.15f,1.12f}
    };

    inline Style SelectedStyle(float value)
    {
        if (value == 1.0f) return Style::Ember;
        if (value == 2.0f) return Style::Rime;
        return Style::Silver;
    }

    inline const Effect& Profile(Style style) { return effects[static_cast<unsigned>(style)]; }

    inline std::string RibbonName(const Effect& effect, unsigned stroke)
    {
        return std::string(effect.name) + (stroke ? "Echo"+std::to_string(stroke) : "") + ".nif";
    }
}

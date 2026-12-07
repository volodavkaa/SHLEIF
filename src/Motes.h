#pragma once

#include "Ribbon.h"
#include "Effects.h"
#include <cstdint>

namespace shleif
{
    constexpr std::size_t smokeSlots = 16;
    constexpr std::size_t moteSlots = 76;

    struct Mote
    {
        Point origin{}, velocity{}, sideways{}, alongSweep{};
        float born{}, life{}, size{}, phase{}, spin{};
        Style style{Style::Silver};
    };

    struct MotePose
    {
        Point center;
        float size, alpha, angle;
    };

    inline MotePose PoseMote(const Mote& mote, bool smoke, float now)
    {
        const float age = now - mote.born;
        if (mote.life <= 0 || age < 0 || age >= mote.life) {
            return {};
        }
        const float t = age / mote.life;
        const float drag = smoke ? 5.0f : 2.0f;
        const float travel = -std::expm1(-drag * age) / drag;
        const auto& effect = Profile(mote.style);
        const float curl = smoke ? (std::sin(mote.phase + 3.4f*t) - std::sin(mote.phase)) * 2.4f*t : 0;
        const Point center{ mote.origin.x + mote.velocity.x*travel + mote.sideways.x*curl,
            mote.origin.y + mote.velocity.y*travel + mote.sideways.y*curl,
            mote.origin.z + mote.velocity.z*travel + (smoke ? effect.vaporLift : effect.fleckLift)*age*age };
        const float attack = std::min(1.0f, t / (smoke ? 0.13f : 0.045f));
        const float fade = (1-t)*(1-t)*(1+2*t);
        const float glint = 0.64f + 0.36f * std::pow(std::cos(mote.phase + 4.1f*t), 4.0f);
        return { center, mote.size * (smoke ? 0.78f + 0.72f*t : 1.0f - 0.27f*t),
            attack*fade*(smoke ? 0.93f : glint), mote.phase + mote.spin*age };
    }

    class Motes
    {
    public:
        std::array<Mote, moteSlots> slots{};
        void BeginSwing() { untilSmoke_ = 2.5f; untilFiling_ = 1.0f; traveled_ = 0.0f; }

        void Emit(Section from, Section to, float then, float now, bool power, Style style = Style::Silver)
        {
            const float distance = std::sqrt(DistanceSquared(from.tip, to.tip));
            if (distance < 0.01f || now <= then || !std::isfinite(distance)) {
                return;
            }
            const Point direction{ (to.tip.x-from.tip.x)/distance, (to.tip.y-from.tip.y)/distance,
                (to.tip.z-from.tip.z)/distance };
            const float horizontal = std::hypot(direction.x, direction.y);
            const Point side = horizontal > 0.01f ? Point{ -direction.y/horizontal, direction.x/horizontal, 0 }
                                                  : Point{ 1, 0, 0 };
            const auto& effect = Profile(style);
            auto emitKind = [&](bool smoke, float& next) {
                while (next <= distance) {
                    const float fraction = next / distance;
                    auto& mote = smoke ? slots[smokeIndex_++ % smokeSlots]
                                       : slots[smokeSlots + filingIndex_++ % (moteSlots-smokeSlots)];
                    mote.style = style;
                    const auto inner = Interpolate(from.inner, to.inner, fraction);
                    const auto tip = Interpolate(from.tip, to.tip, fraction);
                    const float opening = std::min(1.0f, (traveled_ + next)/60.0f);
                    const float across = smoke ? 0.48f + Random()*0.51f : 0.24f + Random()*0.98f;
                    mote.origin = Interpolate(inner, tip, std::lerp(0.97f, across, opening));
                    const float drift = smoke ? 3 + 7*Random() : (16 + 34*Random())*effect.fleckSpeed;
                    const float spread = (Random()-0.5f) * (smoke ? 14 : 46);
                    mote.velocity = { direction.x*drift + side.x*spread, direction.y*drift + side.y*spread,
                        direction.z*drift + 5 + Random()*(smoke ? 10 : 24) };
                    mote.sideways = side;
                    mote.alongSweep = direction;
                    mote.born = std::lerp(then, now, fraction);
                    mote.life = (smoke ? 0.52f + 0.17f*Random() : 0.38f + 0.16f*Random()) * (power ? 1.14f : 1.0f);
                    mote.size = (smoke ? 9.0f + 5.0f*Random() : 0.90f + 0.78f*Random()) * (power ? 1.18f : 1.0f);
                    if (smoke) mote.size *= 0.68f + 0.32f*opening;
                    else mote.size *= effect.fleckSize;
                    mote.life *= smoke ? effect.vaporLife : effect.fleckLife;
                    mote.phase = Random()*6.283185f;
                    mote.spin = (Random()-0.5f)*(smoke ? 1.6f : 8.0f*effect.fleckSpin);
                    next += (smoke ? 24.0f : 6.8f)*(0.85f + 0.3f*Random())*(power ? 0.82f : 1.0f);
                }
                next -= distance;
            };
            emitKind(true, untilSmoke_);
            emitKind(false, untilFiling_);
            traveled_ += distance;
        }

    private:
        float Random()
        {
            random_ = random_ * 1664525u + 1013904223u;
            return static_cast<float>(random_ >> 8) / 16777216.0f;
        }
        std::uint32_t random_ = 941u, smokeIndex_ = 0, filingIndex_ = 0;
        float untilSmoke_ = 6, untilFiling_ = 3, traveled_{};
    };
}

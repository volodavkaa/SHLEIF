#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace shleif
{
    constexpr std::size_t ribbonRows = 25;
    constexpr float bindRowWidth = 32.0f;

    struct Point
    {
        float x;
        float y;
        float z;
    };

    struct Section
    {
        Point tip;
        Point inner;
    };

    inline Point Interpolate(Point from, Point to, float fraction)
    {
        return { std::lerp(from.x, to.x, fraction), std::lerp(from.y, to.y, fraction),
            std::lerp(from.z, to.z, fraction) };
    }

    inline float DistanceSquared(Point a, Point b)
    {
        const auto dx = a.x - b.x;
        const auto dy = a.y - b.y;
        const auto dz = a.z - b.z;
        return dx * dx + dy * dy + dz * dz;
    }

    // Cubic Hermite interpolation with time-weighted tangents. Limit the departure
    // from the measured chord on reversals and abrupt animation transitions.
    inline Point CurvePoint(Point prior, Point a, Point b, Point next, float t, float left, float right)
    {
        const auto chord = Interpolate(a,b,t);
        const auto s = t*(1-t);
        auto coordinate = [&](float p, float start, float end, float n) {
            return s*((1-t)*((end-p)*left-(end-start)) - t*((n-start)*right-(end-start)));
        };
        Point offset{coordinate(prior.x,a.x,b.x,next.x), coordinate(prior.y,a.y,b.y,next.y),
                     coordinate(prior.z,a.z,b.z,next.z)};
        const float size = std::sqrt(DistanceSquared({},offset));
        const float limit = std::min(4.0f, 0.16f*std::sqrt(DistanceSquared(a,b)));
        const float scale = size > limit ? limit/size : 1.0f;
        return { chord.x+scale*offset.x, chord.y+scale*offset.y, chord.z+scale*offset.z };
    }

    class Ribbon
    {
    public:
        void Clear() { size_ = 0; }

        void Push(float time, Section section)
        {
            if (size_ != 0 && time <= At(size_ - 1).time) {
                return;
            }
            samples_[next_] = { time, section };
            next_ = (next_ + 1) % samples_.size();
            size_ = std::min(size_ + 1, samples_.size());
        }

        const Section* Latest() const
        {
            return size_ ? &At(size_ - 1).section : nullptr;
        }

        bool Resample(float now, float lifetime, std::array<Section, ribbonRows>& rows) const
        {
            if (size_ < 2) {
                return false;
            }

            const float oldest = std::max(now - lifetime, At(0).time);
            const float newest = At(size_ - 1).time;
            if (newest - oldest < 0.001f) {
                return false;
            }

            std::size_t nextSample = 1;
            for (std::size_t row = 0; row < rows.size(); ++row) {
                const float along = static_cast<float>(row) / static_cast<float>(rows.size() - 1);
                const float time = std::lerp(oldest, newest, along);
                while (nextSample + 1 < size_ && At(nextSample).time < time) {
                    ++nextSample;
                }

                const auto& before = At(nextSample - 1);
                const auto& after = At(nextSample);
                const auto blend = std::clamp((time - before.time) / (after.time - before.time), 0.0f, 1.0f);
                auto& section = rows[row];
                const auto& prior = At(nextSample > 1 ? nextSample-2 : 0);
                const auto& next = At(std::min(nextSample+1, size_-1));
                const float dt = after.time-before.time;
                const float left = dt/(after.time-prior.time);
                const float right = dt/(next.time-before.time);
                section.tip = CurvePoint(prior.section.tip, before.section.tip, after.section.tip, next.section.tip, blend, left, right);
                section.inner = CurvePoint(prior.section.inner, before.section.inner, after.section.inner, next.section.inner, blend, left, right);

                const float belly = std::min(along / 0.68f, 1.0f);
                const float nearBlade = std::max((along - 0.78f) / 0.22f, 0.0f);
                const float taper = (0.025f + 0.975f * belly*(2-belly)) * (1-0.79f*nearBlade*nearBlade);
                section.inner = Interpolate(section.tip, section.inner, taper);
            }

            return true;
        }

    private:
        struct Sample
        {
            float time;
            Section section;
        };

        const Sample& At(std::size_t index) const
        {
            return samples_[(next_ + samples_.size() - size_ + index) % samples_.size()];
        }

        std::array<Sample, 160> samples_{};
        std::size_t next_ = 0;
        std::size_t size_ = 0;
    };
}

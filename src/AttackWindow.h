#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>
#include <string_view>
#include "Ribbon.h"

namespace shleif
{
    enum AttackMarker : std::uint32_t { preHit = 1, weaponSwing = 2, hit = 4, collision = 8, attackEnd = 16 };
    constexpr unsigned startMarkers = preHit | weaponSwing | collision;
    enum class AttackPhase { idle, draw, strike, recovery };

    inline unsigned GraphMarker(std::string_view tag, std::string_view payload)
    {
        auto equal = [](std::string_view text, std::string_view lower) {
            return std::equal(text.begin(),text.end(),lower.begin(),lower.end(),[](char a, char b) {
                return (a >= 'A' && a <= 'Z' ? a-'A'+'a' : a) == b;
            });
        };
        if (equal(tag,"prehitframe")) return preHit;
        if (equal(tag,"weaponswing")) return weaponSwing;
        if (equal(tag,"hitframe")) return hit;
        if (equal(tag,"attackstop") || equal(tag,"mco_recovery") || equal(tag,"collision_attackend")) return attackEnd;
        const auto dot = tag.find('.');
        const auto name = tag.substr(0,dot);
        // Removing one collider ends its damage window. The blade can still be
        // moving, and a multi-hit animation can add more colliders afterward.
        if (!equal(name,"collision_add")) return 0;
        if (dot != tag.npos) payload = tag.substr(dot+1);
        while (!payload.empty()) {
            const auto sep = payload.find('|');
            if (equal(payload.substr(0,sep),"node(weapon)")) return collision;
            if (sep == payload.npos) break;
            payload.remove_prefix(sep+1);
        }
        return 0;
    }

    // The graph can deliver the old attack's end and the next attack's start between updates.
    inline unsigned AppendMarker(unsigned pending, unsigned marker)
    {
        if (marker == attackEnd) return attackEnd;
        if (pending == attackEnd && marker == hit) return pending;
        return pending | marker;
    }

    struct AttackFrame { bool begin, sample, checkMotion, strikeBegan; };

    class AttackWindow
    {
    public:
        void ReleaseMotion() { Seal(); motionEnded_ = true; }

        AttackFrame Advance(float now, AttackPhase phase, bool blocked, std::uint32_t markers, bool power)
        {
            const auto previous = previous_;
            previous_ = phase;
            const bool driving = phase == AttackPhase::draw || phase == AttackPhase::strike;
            const bool wasDriving = previous == AttackPhase::draw || previous == AttackPhase::strike;
            const bool stateStart = (driving && !wasDriving) ||
                (phase == AttackPhase::strike && previous == AttackPhase::draw);
            const bool enteredRecovery = (previous == AttackPhase::strike && phase == AttackPhase::draw) ||
                (!driving && (wasDriving || (phase == AttackPhase::recovery && previous != phase)));
            if (blocked) {
                lastActivity_ = now;
                pendingWindup_ = false;
                Seal();
                return {};
            }
            const bool graphEnd = (markers & attackEnd) != 0;
            const bool freshDraw = phase == AttackPhase::draw && previous != phase;
            if (graphEnd || freshDraw || (stateStart && !active_ && previous != AttackPhase::draw))
                lastStart_.fill(-1.0f);
            // Debounce each graph annotation against its own last delivery. A long
            // wind-up does not turn a duplicated weaponSwing into a second attack.
            const auto rawStarts = markers & startMarkers;
            for (std::size_t i = 0; i < kinds_.size(); ++i) {
                if (rawStarts & kinds_[i]) {
                    if (now - lastStart_[i] < .085f) markers &= ~kinds_[i];
                    lastStart_[i] = now;
                }
            }
            if (graphEnd) pendingWindup_ = false;
            const bool stalePhase = phase == AttackPhase::strike || phase == AttackPhase::recovery;
            const bool queuedWindup = (markers & (startMarkers | hit)) == preHit &&
                stalePhase && (!active_ || (seen_ & preHit));
            if (queuedWindup) {
                // Keep drawing the current stroke if kHit still describes it.
                pendingWindup_ = true;
                windupUntil_ = now + (power ? .65f : .45f);
                markers &= ~preHit;
            }
            if (pendingWindup_) {
                const bool confirmed = !queuedWindup && (phase == AttackPhase::draw || stateStart ||
                    (markers & weaponSwing) || (!active_ && (markers & (hit | collision))));
                if (confirmed) {
                    pendingWindup_ = false;
                    markers |= preHit;
                } else if (now > windupUntil_) {
                    pendingWindup_ = false;
                    if (!active_ && phase == AttackPhase::strike) markers |= preHit;
                } else if (!active_ && !graphEnd) {
                    return {};
                }
            }
            if (motionEnded_ && !graphEnd && !freshDraw && !enteredRecovery && !(markers & preHit)) {
                // A delayed impact or collider for a physically closed stroke
                // must not allocate a new ribbon while the graph stays in strike.
                if (seen_ & (preHit | weaponSwing)) markers &= ~collision;
                if ((seen_ & preHit) && !(seen_ & weaponSwing)) markers &= ~weaponSwing;
            }
            const bool start = (markers & startMarkers) != 0;
            if ((markers & attackEnd) || enteredRecovery) {
                lastActivity_ = now;
                Seal();
                if (!start) return {};
            }
            markers &= ~attackEnd;
            if (active_ && !driving && now > graceUntil_) {
                active_ = false;
                sealed_ = phase != AttackPhase::idle || seen_ != hit;
            }
            // Some unannotated state machines stay idle and emit only hitFrame.
            // Accept an isolated hit again after a quiet interval between strokes.
            if (!active_ && phase == AttackPhase::idle && previous == phase && now-lastActivity_ > .42f)
                sealed_ = false;
            if (driving || markers) lastActivity_ = now;
            // A late hitFrame can still belong to a closed swing. Only a fresh start
            // annotation or a new drive state can rearm it during recovery.
            const unsigned repeatable = ((seen_ | markers) & (preHit | weaponSwing)) ? preHit | weaponSwing : startMarkers;
            const bool repeat = active_ && (seen_ & markers & repeatable);
            const bool begin = repeat || (!active_ && (start || stateStart || (!sealed_ && (markers & hit))));
            if (begin) {
                // A confirmed new wind-up can have a swing annotation very close
                // to the preceding swing's. Only carry this frame's kinds forward.
                if (markers & preHit) {
                    for (std::size_t i = 0; i < kinds_.size(); ++i)
                        if (!(markers & kinds_[i])) lastStart_[i] = -1.f;
                }
                seen_ = 0;
                checkMotion_ = false;
                motionEnded_ = false;
                sealed_ = false;
                active_ = true;
            }
            if (!active_) return {};
            if (markers) {
                seen_ |= markers;
                graceUntil_ = now + (power ? 0.32f : 0.23f);
            }
            checkMotion_ |= phase == AttackPhase::strike || (markers & (weaponSwing | hit | collision)) != 0;
            const bool strikeBegan = phase == AttackPhase::strike && previous == AttackPhase::draw;
            return { begin, true, checkMotion_, strikeBegan };
        }

    private:
        void Seal() { active_ = false; sealed_ = true; motionEnded_ = false; }
        std::uint32_t seen_{};
        AttackPhase previous_{AttackPhase::idle};
        bool active_{}, sealed_{}, checkMotion_{};
        static constexpr std::array<unsigned, 3> kinds_{preHit, weaponSwing, collision};
        std::array<float, 3> lastStart_{-1.f, -1.f, -1.f};
        bool pendingWindup_{}, motionEnded_{};
        float graceUntil_{}, lastActivity_{}, windupUntil_{};
    };

    enum class SweepStep { sample, hold, release };

    class SweepMotion
    {
    public:
        // Actor-local tip velocity, normalized by blade length, keeps walking and
        // turning in place out of the attack/recovery decision.
        SweepStep Advance(Point before, Point after, float length, float dt, bool power)
        {
            if (!(length > 0 && dt > 0)) return SweepStep::hold;
            const float inv = 1.f / (length * dt);
            const Point velocity{(after.x-before.x)*inv,(after.y-before.y)*inv,(after.z-before.z)*inv};
            const float speed = std::sqrt(DistanceSquared({},velocity));
            if (travel_ >= .35f && peak_ > 1.0f) {
                if (speed < std::clamp(.18f * peak_, .45f, .90f)) {
                    reverseFrames_ = 0;
                    reverseTime_ = reverseTravel_ = 0;
                    slowTime_ += dt;
                    // Impact pauses and charged swings can resume after a short stop.
                    return slowTime_ >= (power ? .20f : .14f) ? SweepStep::release : SweepStep::hold;
                }
                slowTime_ = 0;
                const float dot = velocity.x*tangent_.x + velocity.y*tangent_.y + velocity.z*tangent_.z;
                const float magnitude = std::sqrt(DistanceSquared({},tangent_));
                if (dot < -.30f*speed*magnitude) {
                    ++reverseFrames_;
                    reverseTime_ += dt;
                    reverseTravel_ += speed * dt;
                    // Freeze the ribbon immediately, but allow a transient reversal.
                    return reverseFrames_ >= 2 && reverseTime_ >= .04f && reverseTravel_ >= .10f
                        ? SweepStep::release : SweepStep::hold;
                }
            }
            slowTime_ = 0;
            reverseFrames_ = 0;
            reverseTime_ = reverseTravel_ = 0;
            travel_ += speed*dt;
            peak_ = std::max(speed,peak_);
            tangent_ = Interpolate(tangent_,velocity,1.f-std::exp(-dt/.026f));
            return SweepStep::sample;
        }
    private:
        Point tangent_{};
        float travel_{}, peak_{}, slowTime_{}, reverseTime_{}, reverseTravel_{};
        unsigned reverseFrames_{};
    };

    struct Afterglow { float window, sampleTime, opacity; };

    inline Afterglow FadeStroke(float now, float lastMotion, bool power)
    {
        const float window = power ? 0.36f : 0.26f;
        const float hold = power ? 0.18f : 0.12f;
        const float fade = power ? 0.49f : 0.34f;
        const float t = std::clamp((now - lastMotion - hold) / fade, 0.0f, 1.0f);
        return { window, lastMotion, (1-t)*(1-t)*(1+2*t) };
    }
}

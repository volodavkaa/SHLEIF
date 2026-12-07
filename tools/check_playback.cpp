#include "../src/AttackWindow.h"
#include "../src/Motes.h"
#include "../src/PrecisionTrails.h"
#include <cassert>
#include <iostream>

int main()
{
    using namespace shleif;
    using Phase = AttackPhase;
    assert(GraphMarker("Collision_Remove.node(WEAPON)", "") == 0);
    assert(GraphMarker("collision_Remove", "ID(1)|NODE(Weapon)") == 0);
    assert(GraphMarker("Collision_Remove.Node(SHIELD)", "") == 0);
    assert(GraphMarker("MCO_Recovery", "") == attackEnd && GraphMarker("attackStop", "") == attackEnd);
    assert(GraphMarker("Collision_AttackEnd", "") == attackEnd && GraphMarker("MCO_WinOpen", "") == 0);
    assert(AppendMarker(AppendMarker(preHit,attackEnd), hit) == attackEnd);
    assert(AppendMarker(AppendMarker(attackEnd,preHit),hit) == (attackEnd | preHit | hit));
    for (int fps : {30, 60, 144, 240}) {
        const float dt = 1.0f / fps;
        AttackWindow gate;
        assert(!gate.Advance(0, Phase::idle, false, 0, false).sample);
        assert(gate.Advance(dt, Phase::idle, false, weaponSwing, false).begin);
        assert(gate.Advance(2*dt, Phase::idle, false, 0, false).sample);
        assert(!gate.Advance(1.f, Phase::idle, false, 0, false).sample);
        assert(gate.Advance(2.f, Phase::strike, false, 0, true).begin);
        assert(!gate.Advance(2.1f, Phase::strike, false, preHit, true).begin);
        assert(!gate.Advance(2.2f, Phase::strike, false, weaponSwing, true).begin);
        assert(gate.Advance(2.65f, Phase::strike, false, hit, true).sample);
        assert(!gate.Advance(2.75f, Phase::strike, false, preHit, false).begin);
        assert(gate.Advance(2.78f, Phase::strike, false, weaponSwing, false).begin);
        assert(!gate.Advance(2.8f, Phase::idle, true, hit, false).sample);
        assert(gate.Advance(3.f, Phase::idle, false, collision, false).begin);
        // Active state and a late impact notification persist as the sword returns to guard.
        assert(!gate.Advance(3.1f, Phase::strike, false, attackEnd, false).sample);
        assert(!gate.Advance(3.12f, Phase::strike, false, hit, false).sample);
        assert(!gate.Advance(3.15f, Phase::recovery, false, 0, false).sample);
        assert(gate.Advance(3.2f, Phase::recovery, false, attackEnd | weaponSwing, false).begin);
        assert(gate.Advance(3.23f, Phase::strike, false, hit, false).sample);
        assert(!gate.Advance(3.26f, Phase::idle, false, 0, false).sample);
        assert(!gate.Advance(3.28f, Phase::idle, false, hit, false).sample);
        assert(gate.Advance(4.f, Phase::idle, false, hit, false).begin);
        assert(gate.Advance(4.28f, Phase::idle, false, hit, false).begin);
        AttackWindow stateOnly;
        assert(stateOnly.Advance(0, Phase::draw, false, 0, false).begin);
        assert(!stateOnly.Advance(.1f, Phase::strike, false, 0, false).begin);
        assert(!stateOnly.Advance(.4f, Phase::draw, false, hit, false).sample);
        assert(stateOnly.Advance(.52f, Phase::strike, false, 0, false).begin);

        for (bool slowRecovery : {false,true}) {
            SweepMotion movement;
            Point tip{};
            const float length = 85.f;
            for (int i=0; i<fps/2; ++i) {
                Point next{tip.x + 2.2f*length*dt,0,0};
                assert(movement.Advance(tip,next,length,dt,false) == SweepStep::sample);
                tip = next;
            }
            // A quick reversal or a slow reposition must contribute zero new sections or particles.
            bool released = false;
            for (int i=0; i<fps/5 && !released; ++i) {
                Point next{tip.x+(slowRecovery ? .06f : -2.2f)*length*dt,0,0};
                const auto result = movement.Advance(tip,next,length,dt,false);
                assert(result != SweepStep::sample);
                released = result == SweepStep::release;
                tip = next;
            }
            assert(released);
        }
        for (bool power : {false,true}) {
            // A single animation blend or an impact pause does not end the same swing.
            constexpr float length = 85.f;
            SweepMotion movement;
            Point tip{};
            for (int i=0; i<fps/5; ++i) {
                const Point next{tip.x + (3.f*length)*dt,0,0};
                assert(movement.Advance(tip,next,length,dt,power) == SweepStep::sample);
                tip = next;
            }
            Point blend{tip.x - .18f*length,0,0};
            assert(movement.Advance(tip,blend,length,dt,power) == SweepStep::hold);
            assert(movement.Advance(blend,tip,length,dt,power) == SweepStep::sample);
            for (int i=0; i<static_cast<int>(fps*(power ? .15f : .10f)); ++i)
                assert(movement.Advance(tip,tip,length,dt,power) == SweepStep::hold);
            Point resumed{tip.x + (2.f*length)*dt,0,0};
            assert(movement.Advance(tip,resumed,length,dt,power) == SweepStep::sample);

            Ribbon ribbon;
            Motes air;
            air.BeginSwing();
            float last = 0;
            for (int i = 0; i <= fps/4; ++i) {
                const float t = i*dt;
                float angle = 12*t;
                Section b{ {100*std::cos(angle),100*std::sin(angle),0},
                           { 45*std::cos(angle), 45*std::sin(angle),0} };
                if (auto* old = ribbon.Latest()) air.Emit(*old, b, last, t, power);
                ribbon.Push(t,b);
                last = t;
            }
            const auto held = FadeStroke(last+0.1f, last, power);
            const auto fading = FadeStroke(last+0.30f, last, power);
            std::array<Section,ribbonRows> rows;
            assert(held.opacity == 1 && held.sampleTime == last);
            assert(ribbon.Resample(fading.sampleTime, fading.window, rows));
            auto frozen = rows;
            assert(ribbon.Resample(held.sampleTime, held.window, rows));
            for (std::size_t i=0; i<rows.size(); ++i) {
                assert(DistanceSquared(rows[i].tip,frozen[i].tip) == 0);
                assert(DistanceSquared(rows[i].inner,frozen[i].inner) == 0);
            }
            assert(fading.opacity > 0 && fading.opacity < 1);
            assert(FadeStroke(last+(power ? 0.68f : 0.47f), last, power).opacity == 0);
            int wisps = 0, glints = 0;
            for (std::size_t i = 0; i < air.slots.size(); ++i) {
                const bool smoke = i < smokeSlots;
                if (PoseMote(air.slots[i], smoke, last+0.10f).alpha > 0.1f)
                    smoke ? ++wisps : ++glints;
            }
            assert(wisps >= 7 && glints >= 15);
            std::cout << fps << " fps " << (power ? "power" : "normal") << ": "
                      << wisps << " wisps and " << glints << " glints after release\n";
        }
    }
    for (bool power : {false, true}) {
        AttackWindow multiHit;
        const auto impactStart = GraphMarker("Collision_Add.Node(WEAPON)", "");
        const auto impactStop = GraphMarker("Collision_Remove.Node(WEAPON)", "");
        assert(multiHit.Advance(.01f, Phase::draw, false, preHit, power).begin);
        const auto strike = multiHit.Advance(.11f, Phase::strike, false, weaponSwing | impactStart, power);
        assert(strike.sample && strike.strikeBegan && !strike.begin);
        const auto afterImpact = multiHit.Advance(.24f, Phase::strike, false, impactStop | hit, power);
        assert(afterImpact.sample && !afterImpact.begin);
        const auto nextImpact = multiHit.Advance(.31f, Phase::strike, false, impactStart, power);
        assert(nextImpact.sample && !nextImpact.begin);
        const auto duplicateWindup = multiHit.Advance(.35f, Phase::strike, false, preHit, power);
        assert(duplicateWindup.sample && !duplicateWindup.begin);
        const auto lateHit = multiHit.Advance(.39f, Phase::strike, false, hit, power);
        assert(lateHit.sample && !lateHit.begin);
        assert(!multiHit.Advance(.47f, Phase::recovery, false, attackEnd, power).sample);
        assert(multiHit.Advance(.51f, Phase::draw, false, preHit, power).begin);

        AttackWindow gate;
        assert(gate.Advance(.01f, Phase::draw, false, preHit, power).begin);
        assert(!gate.Advance(.20f, Phase::strike, false, weaponSwing | collision, power).begin);
        for (int i = 1; i <= 12; ++i)
            assert(!gate.Advance(.20f + i*.01f, Phase::strike, false, weaponSwing, power).begin);
        gate.ReleaseMotion(); // Motion detected the end before the graph's duplicate arrived.
        assert(!gate.Advance(.33f, Phase::strike, false, weaponSwing, power).sample);
        assert(!gate.Advance(.335f, Phase::strike, false, collision, power).sample);
        assert(gate.Advance(.34f, Phase::strike, false, attackEnd | weaponSwing, power).begin);
        assert(!gate.Advance(.35f, Phase::strike, false, weaponSwing, power).begin);
        assert(gate.Advance(.51f, Phase::strike, false, weaponSwing, power).begin);
        AttackWindow physicsFirst;
        assert(physicsFirst.Advance(.01f, Phase::strike, false, collision, power).begin);
        assert(!physicsFirst.Advance(.17f, Phase::strike, false, collision | weaponSwing, power).begin);

        for (auto next : {Phase::draw, Phase::strike}) {
            AttackWindow combo;
            assert(!combo.Advance(0, Phase::strike, false, preHit, power).sample);
            assert(!combo.Advance(.04f, Phase::recovery, false, 0, power).sample);
            assert(combo.Advance(.26f, next, false, weaponSwing | collision, power).begin);
            assert(!combo.Advance(.27f, Phase::strike, false, weaponSwing, power).begin);
            assert(combo.Advance(.30f, Phase::draw, false, attackEnd | preHit, power).begin);
            assert(!combo.Advance(.32f, Phase::strike, false, weaponSwing, power).begin);
        }
        AttackWindow stale;
        assert(!stale.Advance(0, Phase::strike, false, preHit, power).sample);
        assert(stale.Advance(.70f, Phase::strike, false, 0, power).begin);
        AttackWindow cancelled;
        assert(!cancelled.Advance(0, Phase::recovery, false, preHit, power).sample);
        assert(!cancelled.Advance(.03f, Phase::recovery, false, attackEnd, power).sample);
        assert(!cancelled.Advance(.04f, Phase::recovery, false, hit, power).sample);
    }
    assert(SelectedStyle(-1) == Style::Silver && SelectedStyle(3) == Style::Silver);
    assert(SelectedStyle(1) == Style::Ember && SelectedStyle(2) == Style::Rime);
    Motes particles[3];
    Section start{{0,0,0},{0,-30,0}}, end{{80,0,0},{80,-30,0}};
    for (unsigned i=0; i<3; ++i) {
        particles[i].BeginSwing();
        particles[i].Emit(start,end,0,.1f,true,SelectedStyle(static_cast<float>(i)));
        assert(particles[i].slots[smokeSlots].style == static_cast<Style>(i));
        assert(PoseMote(particles[i].slots[smokeSlots],false,.24f).alpha > 0);
    }
    const auto ember = PoseMote(particles[1].slots[smokeSlots],false,.30f);
    const auto ice = PoseMote(particles[2].slots[smokeSlots],false,.30f);
    assert(ember.center.z > ice.center.z && ice.size > ember.size && ember.angle != ice.angle);
    // A long curved drive passes the reversal check even when the tip has
    // turned through more than 180 degrees since the start of the strike.
    for (int fps : {30,60,144,240}) {
        SweepMotion move;
        Point last{100,0,0};
        for (int i=1;i<=fps;++i) {
            float theta=4.f*i/fps;
            Point next{100*std::cos(theta),0,100*std::sin(theta)};
            assert(move.Advance(last,next,100,1.f/fps,false)==SweepStep::sample);
            last=next;
        }
    }
    // Equal numeric transforms on distinct actors/hands must never match by value.
    struct Hand { float rotation, position; } right{1,2}, left=right, npc=right;
    auto match = [&](const Hand& hand, bool precision=true, bool target=false) {
        return precision::IsSwordTrail(&right.rotation, &right.position, &hand.rotation,
            &hand.position, precision, target, 7, 10.f, 1.f);
    };
    assert(match(right) && !match(npc) && !match(left) && !match(right,false) && !match(right,true,true));
    assert(!precision::IsSwordTrail(nullptr, nullptr, &right.rotation, &right.position, true, false, 7, 10.f, 1.f));
}

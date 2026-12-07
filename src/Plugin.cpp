#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>
#include <spdlog/sinks/basic_file_sink.h>

#include "Blade.h"
#include "AttackWindow.h"
#include "Motes.h"
#include "PrecisionTrails.h"
#include "Ribbon.h"

#include <array>
#include <atomic>
#include <cmath>
#include <fstream>
#include <limits>
#include <string_view>

namespace
{
    using AttackState = RE::ATTACK_STATE_ENUM;
    shleif::AttackPhase PhaseOf(AttackState state)
    {
        using Phase = shleif::AttackPhase;
        switch (state) {
        case AttackState::kDraw: return Phase::draw;
        case AttackState::kSwing:
        case AttackState::kHit: return Phase::strike;
        case AttackState::kFollowThrough:
        case AttackState::kNextAttack: return Phase::recovery;
        default: return Phase::idle;
        }
    }
    constexpr bool IsSword(RE::WEAPON_TYPE type)
    {
        return type == RE::WEAPON_TYPE::kOneHandSword || type == RE::WEAPON_TYPE::kTwoHandSword;
    }
    static_assert(IsSword(RE::WEAPON_TYPE::kOneHandSword) && IsSword(RE::WEAPON_TYPE::kTwoHandSword));
    static_assert(!IsSword(RE::WEAPON_TYPE::kOneHandAxe) && !IsSword(RE::WEAPON_TYPE::kTwoHandAxe)
        && !IsSword(RE::WEAPON_TYPE::kOneHandDagger) && !IsSword(RE::WEAPON_TYPE::kOneHandMace));
    constexpr std::size_t strokeCount = 3;
    constexpr char probePath[] = "SHLEIF\\BladeProbe.nif";
    constexpr float minimumJumpDistance = 135.0f;
    constexpr float minMove = 0.4f;

    std::string_view Trim(std::string_view value)
    {
        constexpr auto spaces = " \t\r";
        const auto first = value.find_first_not_of(spaces);
        if (first == std::string_view::npos) {
            return {};
        }
        return value.substr(first, value.find_last_not_of(spaces) - first + 1);
    }

    std::optional<bool> ReadIniFlag(const char* path, std::string_view section, std::string_view key)
    {
        std::ifstream settings(path);
        bool inSection = false;
        std::optional<bool> result;
        for (std::string line; std::getline(settings, line);) {
            auto entry = std::string_view(line);
            if (entry.starts_with("\xEF\xBB\xBF")) {
                entry.remove_prefix(3);
            }
            entry = Trim(entry.substr(0, entry.find(';')));
            if (entry.starts_with('[') && entry.ends_with(']')) {
                inSection = Trim(entry.substr(1, entry.size() - 2)) == section;
                continue;
            }
            const auto equals = entry.find('=');
            if (inSection && equals != std::string_view::npos && Trim(entry.substr(0, equals)) == key) {
                const auto value = Trim(entry.substr(equals + 1));
                if (value == "0" || value == "1") {
                    result = value == "1";
                }
            }
        }
        return result;
    }

    void ReportPrecisionTrails()
    {
        if (!REX::W32::GetModuleHandleW(L"Precision.dll")) {
            return;
        }
        const auto profile = ReadIniFlag("Data/MCM/Settings/Precision.ini", "Trails", "bDisplayTrails");
        const auto defaults = ReadIniFlag("Data/MCM/Config/Precision/settings.ini", "Trails", "bDisplayTrails");
        const auto enabled = profile ? profile : defaults;
        if (enabled && !*enabled) {
            SKSE::log::info("Precision loaded: its weapon trails are disabled in the current configuration.");
        } else {
            SKSE::log::info("Precision loaded: Display Trails may stay enabled for other weapons, hands and actors.");
        }
    }

    void RefreshBranch(RE::NiAVObject& object, RE::NiUpdateData& update)
    {
        object.UpdateWorldData(&update);
        if (auto* node = object.AsNode()) {
            for (auto& child : node->GetChildren()) {
                if (child) {
                    RefreshBranch(*child, update);
                }
            }
        }
        object.UpdateWorldBound();
    }

    RE::NiPointer<RE::NiNode> AttachModel(const char* path, RE::NiNode& parent)
    {
        RE::NiPointer<RE::NiNode> source;
        const auto error = RE::BSModelDB::Demand(path, source, RE::BSModelDB::DBTraits::ArgsType{});
        if (error != RE::BSResource::ErrorCode::kNone || !source) {
            SKSE::log::error("Could not load {}: {}", path, static_cast<int>(error));
            return {};
        }

        auto* clone = source->Clone();
        RE::NiPointer<RE::NiNode> model(clone ? clone->AsNode() : nullptr);
        if (!model) {
            SKSE::log::error("Could not clone {}", path);
            return {};
        }
        model->SetAppCulled(true);
        parent.AttachChild(model.get());
        return model;
    }

    void DetachModel(RE::NiPointer<RE::NiNode>& model)
    {
        if (model && model->parent) {
            model->parent->DetachChild(model.get());
        }
        model.reset();
    }

    shleif::Point AsPoint(const RE::NiPoint3& point)
    {
        return { point.x, point.y, point.z };
    }

    RE::NiPoint3 AsNiPoint(shleif::Point point)
    {
        return { point.x, point.y, point.z };
    }

    const RE::NiCamera* FindCamera(RE::NiAVObject* object)
    {
        if (!object) return nullptr;
        if (auto* camera = netimmerse_cast<RE::NiCamera*>(object)) return camera;
        if (auto* node = object->AsNode()) {
            for (const auto& child : node->GetChildren()) {
                if (const auto* camera = FindCamera(child.get())) return camera;
            }
        }
        return nullptr;
    }

    class SwingEvents : public RE::BSTEventSink<RE::BSAnimationGraphEvent>
    {
    public:
        void Watch(RE::PlayerCharacter& player)
        {
            RE::BSAnimationGraphManagerPtr manager;
            player.GetAnimationGraphManager(manager);
            RE::BSTSmartPointer<RE::BShkbAnimationGraph> graph;
            if (manager) {
                RE::BSSpinLockGuard guard(manager->GetRuntimeData().updateLock);
                if (!manager->graphs.empty()) graph = manager->graphs.front();
            }
            if (graph.get() == watched_.get()) return;
            if (watched_) watched_->RemoveEventSink<RE::BSAnimationGraphEvent>(this);
            watched_ = std::move(graph);
            pending_.store(0);
            if (watched_) watched_->AddEventSink<RE::BSAnimationGraphEvent>(this);
        }

        unsigned Consume() { return pending_.exchange(0); }

        RE::BSEventNotifyControl ProcessEvent(const RE::BSAnimationGraphEvent* event,
            RE::BSTEventSource<RE::BSAnimationGraphEvent>*) override
        {
            if (event && event->tag.c_str() && event->holder == RE::PlayerCharacter::GetSingleton()) {
                const auto marker = shleif::GraphMarker(event->tag.c_str(), event->payload.c_str() ? event->payload.c_str() : "");
                if (marker) {
                    auto pending = pending_.load();
                    while (!pending_.compare_exchange_weak(pending, shleif::AppendMarker(pending, marker))) {}
                }
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    private:
        std::atomic<unsigned> pending_{};
        RE::BSTSmartPointer<RE::BShkbAnimationGraph> watched_;
    };

    class TrailAir
    {
    public:
        shleif::Motes motes;
        void SetStyle(shleif::Style style)
        {
            Clear();
            style_ = style;
            unavailable_ = loggedPoses_ = logged_ = false;
        }

        void Clear()
        {
            slots_ = {};
            DetachModel(model_);
            motes = {};
        }

        void Present(RE::NiNode& actorRoot, const RE::NiPoint3& eye, float now)
        {
            const auto toLocal = actorRoot.world.Invert();
            bool visible = false;
            unsigned smokeCount = 0, filingCount = 0;
            for (std::size_t i = 0; i < slots_.size(); ++i) {
                const bool smoke = i < shleif::smokeSlots;
                const auto& mote = motes.slots[i];
                const auto pose = shleif::PoseMote(mote, smoke, now);
                if (pose.alpha < 0.004f) {
                    if (slots_[i].shape) slots_[i].shape->SetAppCulled(true);
                    continue;
                }
                if (!model_ && !Acquire(actorRoot)) return;
                const auto center = AsNiPoint(pose.center);
                auto facing = eye - center;
                const float distance = facing.Unitize();
                if (distance < 0.01f) {
                    slots_[i].shape->SetAppCulled(true);
                    continue;
                }
                auto along = AsNiPoint(smoke ? mote.alongSweep : mote.velocity);
                along -= facing * along.Dot(facing);
                if (along.Unitize() < 0.01f) {
                    const RE::NiPoint3 up = std::abs(facing.z) > 0.9f ? RE::NiPoint3{1,0,0} : RE::NiPoint3{0,0,1};
                    along = up.UnitCross(facing);
                }
                const float tilt = !smoke && style_ == shleif::Style::Rime
                    ? pose.angle : (smoke ? 0.32f : 0.55f)*std::sin(pose.angle);
                const auto x = along*std::cos(tilt) + along.Cross(facing)*std::sin(tilt);
                RE::NiTransform world;
                world.translate = center;
                world.rotate = RE::NiMatrix3(x, facing, x.Cross(facing)).Transpose();
                world.scale = smoke ? pose.size : std::max(pose.size, std::min(1.75f, distance*0.0025f));
                auto& slot = slots_[i];
                slot.shape->local = toLocal * world;
                slot.material->baseColor.alpha = pose.alpha;
                slot.shape->SetAppCulled(false);
                visible = true;
                if (smoke) ++smokeCount; else ++filingCount;
            }
            if (model_) {
                model_->SetAppCulled(!visible);
                if (visible) {
                    if (auto* fade = model_->AsFadeNode()) fade->GetRuntimeData().currentFade = 1.0f;
                    RE::NiUpdateData update{};
                    RefreshBranch(*model_, update);
                    if (!loggedPoses_ && smokeCount >= 2 && filingCount >= 4) {
                        SKSE::log::info("Posed {} drifting wisps and {} glints facing the render camera", smokeCount, filingCount);
                        loggedPoses_ = true;
                    }
                }
            }
        }

    private:
        bool Acquire(RE::NiNode& parent)
        {
            if (unavailable_) return false;
            const std::string path = std::string("SHLEIF\\") + shleif::Profile(style_).name + "Air.nif";
            model_ = AttachModel(path.c_str(), parent);
            if (model_) {
                for (std::size_t i = 0; i < slots_.size(); ++i) {
                    const RE::BSFixedString name("SHLEIF_Mote_" + std::to_string(i));
                    auto* object = model_->GetObjectByName(name);
                    auto* shape = object ? object->AsTriShape() : nullptr;
                    auto* shader = shape ? netimmerse_cast<RE::BSEffectShaderProperty*>(
                        shape->GetGeometryRuntimeData().shaderProperty.get()) : nullptr;
                    auto* material = shader ? shader->GetMaterial() : nullptr;
                    if (!material || shape->parent != model_.get()) {
                        SKSE::log::error("{}: missing particle surface {}", path, i);
                        slots_ = {};
                        DetachModel(model_);
                        break;
                    }
                    shape->SetAppCulled(true);
                    slots_[i] = { shape, material };
                }
            }
            unavailable_ = !model_;
            if (model_ && !logged_) {
                SKSE::log::info("{} particle system attached: {} slots", shleif::Profile(style_).name, slots_.size());
                logged_ = true;
            }
            return !unavailable_;
        }
        struct Slot { RE::BSTriShape* shape{}; RE::BSEffectShaderMaterial* material{}; };
        std::array<Slot, shleif::moteSlots> slots_{};
        RE::NiPointer<RE::NiNode> model_;
        bool unavailable_ = false;
        bool logged_ = false;
        bool loggedPoses_ = false;
        shleif::Style style_ = shleif::Style::Silver;
    };

    class WeaponTrail
    {
        struct Stroke {
            shleif::Ribbon history;
            RE::NiPointer<RE::NiNode> model;
            float lastMotion{};
            bool power{};
            unsigned serial{};
            bool loggedPose{};
        };
    public:
        void EnableBladeMarkers(bool enabled) { bladeMarkers_ = enabled; }

        void LoadMenuSettings()
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            if (!data) return;
            menuStyle_ = data->LookupForm<RE::TESGlobal>(0x801, "SHLEIF.esp");
            if (!menuStyle_) SKSE::log::warn("SHLEIF.esp effect setting missing; using Silver");
        }

        void Reset()
        {
            ClearStrokes();
            shleif::precision::Bind(nullptr, 0);
            ClearBlade();
            scene_.reset();
            attachedCell_ = nullptr;
            weaponId_ = 0;
            twoHanded_ = false;
            attacks_ = {};
            events_.Consume();
            now_ = 0.0f;
        }

        void Update(RE::PlayerCharacter& player, float delta)
        {
            if (!std::isfinite(delta) || delta < 0.0f || delta > 0.45f) {
                Reset();
                return;
            }
            if (delta == 0.0f) {
                return;
            }
            const auto selection = shleif::SelectedStyle(menuStyle_ ? menuStyle_->value : 0.0f);
            if (style_ != selection) {
                Reset();
                style_ = selection;
                air_.SetStyle(selection);
                meshUnavailable_ = loggedFirstPose_ = false;
                SKSE::log::info("MCM selected {} trail", shleif::Profile(style_).name);
            }
            events_.Watch(player);
            auto markers = events_.Consume();

            const auto* camera = RE::PlayerCamera::GetSingleton();
            const auto* item = player.GetEquippedObject(false);
            const auto* sword = item ? item->As<RE::TESObjectWEAP>() : nullptr;
            const auto* actorState = player.AsActorState();
            auto* cell = player.GetParentCell();
            auto* thirdPerson = player.Get3D(false);
            auto* root = thirdPerson ? thirdPerson->AsNode() : nullptr;
            if (!camera || !camera->IsInThirdPerson() || !actorState || !root || !cell || !sword
                || !std::isfinite(root->world.scale) || root->world.scale <= 0.0f
                || actorState->GetWeaponState() != RE::WEAPON_STATE::kDrawn
                || actorState->GetLifeState() != RE::ACTOR_LIFE_STATE::kAlive
                || player.IsInKillMove()) {
                Reset();
                return;
            }

            const auto formID = sword->GetFormID();
            const auto weaponType = sword->GetWeaponType();
            const bool twoHanded = weaponType == RE::WEAPON_TYPE::kTwoHandSword;
            if (!IsSword(weaponType)) {
                if (formID != lastUnsupportedWeapon_) {
                    SKSE::log::debug("Weapon {:08X} uses unsupported animation type {}", formID,
                        static_cast<std::uint32_t>(weaponType));
                    lastUnsupportedWeapon_ = formID;
                }
                Reset();
                return;
            }
            if (cell != attachedCell_ || formID != weaponId_ || twoHanded != twoHanded_ || scene_.get() != root) {
                Reset();
                attachedCell_ = cell;
                weaponId_ = formID;
                twoHanded_ = twoHanded;
                scene_.reset(root);
                SKSE::log::debug("Tracking {} sword {:08X}", twoHanded ? "two-handed" : "one-handed", formID);
            }

            now_ += delta;
            const auto actorPosition = AsPoint(root->world.translate);
            if (lastActorPosition_ && shleif::DistanceSquared(actorPosition, *lastActorPosition_) >
                    minimumJumpDistance * minimumJumpDistance) {
                ClearStrokes();
                previousBlade_.reset();
                previousLocalTip_.reset();
                sweep_ = {};
                air_.Clear();
            }
            lastActorPosition_ = actorPosition;
            const auto state = actorState->GetAttackState();
            const auto* process = player.GetActorRuntimeData().currentProcess;
            const auto* high = process ? process->high : nullptr;
            const auto* attack = high ? high->attackData.get() : nullptr;
            shleif::precision::Bind(root->GetObjectByName("WEAPON"), formID);
            const auto phase = PhaseOf(state);
            if (shleif::precision::ConsumeSwing() && !(markers & shleif::attackEnd)
                && phase != shleif::AttackPhase::recovery) markers |= shleif::collision;
            const bool blocked = actorState->IsStaggered() || state == AttackState::kBash
                || (!twoHanded && attack && attack->IsLeftAttack());
            const bool power = attack && attack->data.flags.any(RE::AttackData::AttackFlag::kPowerAttack);
            const auto frame = attacks_.Advance(now_, phase, blocked, markers, power);
            UpdateBlade(player, *root, *sword, frame.sample);
            if (frame.begin) {
                sweep_ = {};
                current_ = (current_ + 1) % strokes_.size();
                auto& stroke = strokes_[current_];
                DetachModel(stroke.model);
                stroke.history.Clear();
                stroke.power = power;
                stroke.serial = ++attackSerial_;
                stroke.loggedPose = false;
                air_.motes.BeginSwing();
                SKSE::log::debug("{} weapon swing {:08X}: {} #{} (state {}, markers {:#x})", twoHanded ? "Two-handed" : "One-handed",
                    formID, power ? "power" : "normal", stroke.serial, static_cast<int>(state), markers);
            }
            auto& stroke = strokes_[current_];
            if (frame.sample && power) stroke.power = true;
            const auto blade = WorldBlade(*root);
            const auto localTip = blade ? std::optional{AsPoint(root->world.Invert() * AsNiPoint(blade->tip))} : std::nullopt;
            const float length = blade ? std::sqrt(shleif::DistanceSquared(blade->tip, blade->inner)) : 0.f;
            auto motion = shleif::SweepStep::sample;
            if (frame.strikeBegan) sweep_ = {};
            if (frame.checkMotion && localTip && previousLocalTip_) {
                motion = sweep_.Advance(*previousLocalTip_, *localTip, length / root->world.scale, delta, stroke.power);
                if (motion == shleif::SweepStep::release) {
                    attacks_.ReleaseMotion();
                    SKSE::log::debug("Blade motion ended sword trail #{} (state {}, markers {:#x})",
                        stroke.serial, static_cast<int>(state), markers);
                }
            }
            if (blade && frame.sample && motion == shleif::SweepStep::sample) {
                const auto& effect = shleif::Profile(style_);
                const float fraction = stroke.power ? effect.innerPower : effect.innerNormal;
                auto section = [fraction](const shleif::Section& b) {
                    return shleif::Section{ b.tip, shleif::Interpolate(b.inner, b.tip, fraction) };
                };
                if (!stroke.history.Latest() && previousBlade_ && delta <= 0.10f) {
                    stroke.history.Push(now_-delta, section(*previousBlade_));
                    stroke.lastMotion = now_-delta;
                }
                // A fast half-turn can move the tip by two blade lengths in one frame.
                Track(stroke, section(*blade), *root, std::max(minimumJumpDistance, length * 2.4f + 35.0f));
            }
            previousBlade_ = blade;
            previousLocalTip_ = localTip;

            std::array<shleif::Section, shleif::ribbonRows> sections;
            bool replacementVisible = false;
            for (auto& tail : strokes_) {
                if (!tail.model) continue;
                const auto fade = shleif::FadeStroke(now_, tail.lastMotion, tail.power);
                if (fade.opacity > 0 && tail.history.Resample(fade.sampleTime, fade.window, sections)) {
                    Present(tail, sections, fade.opacity);
                    if (&tail == &stroke && frame.sample && tail.model && !tail.model->GetAppCulled())
                        replacementVisible = true;
                } else {
                    DetachModel(tail.model);
                    tail.history.Clear();
                }
            }
            shleif::precision::Update(replacementVisible, delta);
            if ((now_ <= airUntil_ || airWasVisible_) && camera->cameraRoot) {
                const auto* view = FindCamera(camera->cameraRoot.get());
                air_.Present(*root, view ? view->world.translate : camera->cameraRoot->world.translate, now_);
                airWasVisible_ = now_ <= airUntil_;
            }
        }

    private:
        void ClearBlade()
        {
            air_.Clear();
            airUntil_ = -1.0f;
            airWasVisible_ = false;
            previousBlade_.reset();
            previousLocalTip_.reset();
            sweep_ = {};
            lastActorPosition_.reset();
            DetachModel(probe_);
            blade_.reset();
            weaponModel_.reset();
            nextBladeCheck_ = 0.0f;
            firstRelativeTip_.reset();
            loggedTipMove_ = false;
            warnedBlade_ = false;
        }

        void UpdateBlade(RE::PlayerCharacter& player, RE::NiNode& root, const RE::TESObjectWEAP& sword,
            bool swinging)
        {
            auto* model = shleif::EquippedModel(player, root, sword, twoHanded_);
            if (!model && sword.GetModel()) {
                const std::string_view path(sword.GetModel());
                const auto basename = path.substr(path.find_last_of("/\\") + 1);
                if (basename.ends_with(".nif")) {
                    if (auto* hand = root.GetObjectByName("WEAPON")) {
                        model = hand->GetObjectByName(RE::BSFixedString(basename.substr(0, basename.size() - 4)));
                    }
                }
            }
            if (weaponModel_.get() != model
                || (blade_ && !shleif::DescendsFrom(blade_->reference.get(), &root))) {
                ClearBlade();
                ClearStrokes();
                weaponModel_.reset(model);
            }

            if (!blade_ && now_ >= nextBladeCheck_) {
                nextBladeCheck_ = now_ + 0.4f;
                blade_ = shleif::ResolveBlade(model, root, sword);
                if (blade_) {
                    const auto& [reference, tip, base, source] = *blade_;
                    SKSE::log::info("Blade {:08X} {} via {} on {}: tip ({:.2f}, {:.2f}, {:.2f}), base ({:.2f}, {:.2f}, {:.2f})",
                        weaponId_, sword.GetModel() ? sword.GetModel() : "", source, reference->name.c_str(),
                        tip.x, tip.y, tip.z, base.x, base.y, base.z);
                } else if (now_ > 0.8f && !warnedBlade_) {
                    SKSE::log::warn("Blade {:08X}: {}. Using an estimated trail; blade markers disabled for this model.",
                        weaponId_, model ? "mesh vertices unavailable" : "equipped scene model missing");
                    warnedBlade_ = true;
                }
            }
            if (!blade_) {
                return;
            }
            const auto world = WorldBlade(root);
            if (!world) {
                if (probe_) {
                    probe_->SetAppCulled(true);
                }
                return;
            }
            const auto relativeTip = AsPoint(root.world.Invert() * AsNiPoint(world->tip));
            if (!firstRelativeTip_) {
                firstRelativeTip_ = relativeTip;
                SKSE::log::info("Blade {:08X} world tip ({:.1f}, {:.1f}, {:.1f}) and base ({:.1f}, {:.1f}, {:.1f})",
                    weaponId_, world->tip.x, world->tip.y, world->tip.z, world->inner.x, world->inner.y, world->inner.z);
            } else if (swinging && !loggedTipMove_ && shleif::DistanceSquared(*firstRelativeTip_, relativeTip) > 25.0f) {
                SKSE::log::info("Blade {:08X} tip moved relative to the actor during a swing: ({:.1f}, {:.1f}, {:.1f})",
                    weaponId_, world->tip.x, world->tip.y, world->tip.z);
                loggedTipMove_ = true;
            }
            if (bladeMarkers_) {
                ShowBladeMarkers(root, *world);
            }
        }

        std::optional<shleif::Section> WorldBlade(RE::NiNode& root) const
        {
            if (blade_) {
                const auto& pose = blade_->reference->world;
                const auto tip = pose * blade_->tip;
                const auto base = pose * blade_->base;
                if (std::isfinite(pose.scale) && pose.scale > 0.0f && shleif::IsFinite(tip) && shleif::IsFinite(base)) {
                    return shleif::Section{ AsPoint(tip), AsPoint(base) };
                }
                return std::nullopt;
            }

            const auto* hand = root.GetObjectByName("WEAPON");
            if (!hand || !std::isfinite(hand->world.scale) || hand->world.scale <= 0.0f) {
                return std::nullopt;
            }
            const auto& pose = hand->world;
            const auto center = pose.Invert() * hand->worldBound.center;
            const auto extent = center.y + hand->worldBound.radius / pose.scale;
            const auto reach = std::isfinite(extent) && extent > 20.0f
                ? std::clamp(extent, 25.0f, twoHanded_ ? 170.0f : 100.0f)
                : (twoHanded_ ? 112.0f : 65.0f);
            return shleif::Section{ AsPoint(pose * RE::NiPoint3{ 0.0f, reach, 0.0f }),
                AsPoint(pose * RE::NiPoint3{ 0.0f, reach * 0.14f, 0.0f }) };
        }

        void ShowBladeMarkers(RE::NiNode& root, const shleif::Section& blade)
        {
            if (!probe_ && !probeUnavailable_) {
                probe_ = AttachModel(probePath, root);
                probeUnavailable_ = !probe_;
            }
            if (!probe_) {
                return;
            }
            auto* tip = probe_->GetObjectByName("SHLEIF_BladeTip");
            auto* base = probe_->GetObjectByName("SHLEIF_BladeBase");
            if (!tip || !base) {
                SKSE::log::error("{}: diagnostic marker nodes missing", probePath);
                probeUnavailable_ = true;
                DetachModel(probe_);
                return;
            }
            const auto toRoot = root.world.Invert();
            tip->local.translate = toRoot * AsNiPoint(blade.tip);
            base->local.translate = toRoot * AsNiPoint(blade.inner);
            if (auto* fade = probe_->AsFadeNode()) {
                fade->GetRuntimeData().currentFade = 1.0f;
            }
            probe_->SetAppCulled(false);
            RE::NiUpdateData update{};
            RefreshBranch(*probe_, update);
        }

        void Track(Stroke& stroke, shleif::Section section, RE::NiNode& parent, float jumpDistance)
        {
            if (const auto* previous = stroke.history.Latest()) {
                const float moved = shleif::DistanceSquared(previous->tip, section.tip);
                if (moved < minMove * minMove) {
                    return;
                }
                if (!std::isfinite(moved) || moved > jumpDistance * jumpDistance) {
                    ClearStrokes();
                    air_.Clear();
                    sweep_ = {};
                } else {
                    air_.motes.Emit(*previous, section, stroke.lastMotion, now_, stroke.power, style_);
                    airUntil_ = now_ + 1.0f;
                }
            }

            const bool havePrevious = stroke.history.Latest() != nullptr;
            stroke.history.Push(now_, section);
            stroke.lastMotion = now_;
            if (!stroke.model && havePrevious && !meshUnavailable_) {
                const auto path = "SHLEIF\\" + shleif::RibbonName(shleif::Profile(style_), static_cast<unsigned>(current_));
                stroke.model = AttachModel(path.c_str(), parent);
                meshUnavailable_ = !stroke.model;
            }
        }

        void Present(Stroke& stroke, const std::array<shleif::Section, shleif::ribbonRows>& sections, float opacity)
        {
            auto* root = stroke.model.get();
            if (!root->parent) {
                DetachModel(stroke.model);
                return;
            }

            auto* fade = root->AsFadeNode();
            auto* object = root->GetObjectByName("SHLEIF_Ribbon");
            auto* mesh = object ? object->AsTriShape() : nullptr;
            if (!fade || !mesh) {
                RejectMesh("ribbon scene nodes are missing");
                return;
            }

            auto& geometry = mesh->GetGeometryRuntimeData();
            auto* skin = geometry.skinInstance.get();
            if (!skin || !skin->bones || !skin->skinData || skin->skinData->GetBoneCount() != sections.size()) {
                RejectMesh("ribbon skin is missing its animated rows");
                return;
            }
            const auto* partition = skin->skinPartition.get();
            if (!partition || partition->numPartitions != 1 || !partition->partitions.data()
                || partition->partitions.data()->numBones != sections.size()) {
                RejectMesh("ribbon skin is missing its draw palette");
                return;
            }
            auto* shader = netimmerse_cast<RE::BSEffectShaderProperty*>(geometry.shaderProperty.get());
            auto* material = shader ? shader->GetMaterial() : nullptr;
            if (!material) {
                RejectMesh("ribbon effect material is missing");
                return;
            }

            RE::NiTransform ribbonPose;
            ribbonPose.translate = AsNiPoint(sections.back().tip);
            root->local = root->parent->world.Invert() * ribbonPose;
            const auto toRoot = ribbonPose.Invert();
            for (std::size_t i = 0; i < sections.size(); ++i) {
                auto* bone = skin->bones[i];
                if (!bone || bone->parent != fade) {
                    RejectMesh("ribbon skin refers to a bone outside its scene node");
                    return;
                }
                RE::NiTransform pose;
                pose.translate = AsNiPoint(sections[i].inner);
                auto y = AsNiPoint(sections[i].tip) - pose.translate;
                const float width = y.Unitize();
                if (!(width > 0.0f && std::isfinite(width))) {
                    root->SetAppCulled(true);
                    return;
                }
                const auto before = i == 0 ? 0 : i-1;
                const auto after = std::min(i+1, sections.size()-1);
                auto x = AsNiPoint(sections[after].tip) - AsNiPoint(sections[before].tip);
                x -= y * x.Dot(y);
                if (x.Unitize() < 0.05f) {
                    const auto up = std::abs(y.z) < 0.9f ? RE::NiPoint3{0,0,1} : RE::NiPoint3{1,0,0};
                    x = y.UnitCross(up);
                }
                pose.rotate = RE::NiMatrix3(x, y, x.Cross(y)).Transpose();
                pose.scale = width / shleif::bindRowWidth;
                bone->local = toRoot * pose;
            }

            RE::NiUpdateData update{};
            RefreshBranch(*root, update);
            skin->frameID = std::numeric_limits<std::uint32_t>::max();
            material->baseColor.alpha = opacity * (stroke.power ? 1.0f : 0.94f);
            fade->GetRuntimeData().currentFade = 1.0f;
            root->SetAppCulled(false);
            if (!stroke.loggedPose) {
                SKSE::log::debug("Posed ribbon for weapon swing #{}", stroke.serial);
                stroke.loggedPose = true;
            }
            if (!loggedFirstPose_) {
                const auto span = std::sqrt(shleif::DistanceSquared(sections.front().tip, sections.back().tip));
                SKSE::log::info("{} ribbon attached and posed: {} rows and {} draw bones, span {:.1f}, alpha {:.2f}",
                    shleif::Profile(style_).name, sections.size(), partition->partitions.data()->numBones, span, material->baseColor.alpha);
                loggedFirstPose_ = true;
            }
        }

        void RejectMesh(std::string_view detail)
        {
            SKSE::log::error("{} ribbon: {}", shleif::Profile(style_).name, detail);
            meshUnavailable_ = true;
            ClearStrokes();
        }

        void ClearStrokes()
        {
            for (auto& stroke : strokes_) {
                DetachModel(stroke.model);
                stroke.history.Clear();
            }
        }

        std::array<Stroke, strokeCount> strokes_{};
        std::size_t current_ = strokeCount-1;
        const RE::TESGlobal* menuStyle_{};
        shleif::Style style_ = shleif::Style::Silver;
        SwingEvents events_;
        shleif::AttackWindow attacks_;
        shleif::SweepMotion sweep_;
        std::optional<shleif::Point> previousLocalTip_;
        std::optional<shleif::Section> previousBlade_;
        std::optional<shleif::Point> lastActorPosition_;
        unsigned attackSerial_{};
        TrailAir air_;
        RE::NiPointer<RE::NiNode> probe_;
        RE::NiPointer<RE::NiNode> scene_;
        RE::NiPointer<RE::NiAVObject> weaponModel_;
        std::optional<shleif::Blade> blade_;
        std::optional<shleif::Point> firstRelativeTip_;
        RE::TESObjectCELL* attachedCell_ = nullptr;
        RE::FormID weaponId_ = 0;
        RE::FormID lastUnsupportedWeapon_ = 0;
        float now_ = 0.0f;
        float airUntil_ = -1.0f;
        bool airWasVisible_ = false;
        float nextBladeCheck_ = 0.0f;
        bool twoHanded_ = false;
        bool meshUnavailable_ = false;
        bool bladeMarkers_ = false;
        bool probeUnavailable_ = false;
        bool loggedTipMove_ = false;
        bool warnedBlade_ = false;
        bool loggedFirstPose_ = false;
    };

    WeaponTrail trail;
    REL::Relocation<void (*)(RE::PlayerCharacter*, float)> originalUpdate;

    void UpdatePlayer(RE::PlayerCharacter* player, float delta)
    {
        originalUpdate(player, delta);
        trail.Update(*player, delta);
    }

    void OnMessage(SKSE::MessagingInterface::Message* message)
    {
        switch (message->type) {
        case SKSE::MessagingInterface::kDataLoaded: {
            constexpr std::size_t updateSlot = 0xAD;
            REL::Relocation<std::uintptr_t> playerVtable{ RE::PlayerCharacter::VTABLE[0] };
            originalUpdate = playerVtable.write_vfunc(updateSlot, &UpdatePlayer);
            const bool markers = ReadIniFlag("Data/SKSE/Plugins/SHLEIF.ini", "Debug", "BladeMarkers").value_or(false);
            trail.EnableBladeMarkers(markers);
            trail.LoadMenuSettings();
            shleif::precision::Install();
            SKSE::log::info("SHLEIF three-style trails initialized. Blade markers: {}", markers);
            ReportPrecisionTrails();
            break;
        }
        case SKSE::MessagingInterface::kPreLoadGame:
        case SKSE::MessagingInterface::kNewGame:
            trail.Reset();
            break;
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* skse)
{
    const auto runtime = skse->RuntimeVersion();
    const auto* declaration = SKSE::PluginDeclaration::GetSingleton();
    if (!declaration || runtime < SKSE::RUNTIME_SSE_1_5_97) {
        return false;
    }
    const auto supported = declaration->GetRuntimeCompatibility().GetCompatibleRuntimeVersions();
    if (!std::ranges::any_of(supported, [runtime](const auto& entry) {
            return static_cast<REL::Version>(entry) == runtime;
        })) {
        return false;
    }

    SKSE::Init(skse);
    if (const auto directory = SKSE::log::log_directory()) {
        auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>((*directory / "SHLEIF.log").string(), true);
        auto logger = std::make_shared<spdlog::logger>("SHLEIF", std::move(sink));
        logger->set_level(spdlog::level::debug);
        logger->flush_on(spdlog::level::debug);
        spdlog::set_default_logger(std::move(logger));
    }
    SKSE::log::info("SHLEIF on Skyrim runtime {}", runtime.string("."));
    return SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
}

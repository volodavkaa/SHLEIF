#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>
#include <MinHook.h>
#include <intrin.h>
#include <array>
#include <atomic>
#include <mutex>
#include "PrecisionTrails.h"

namespace shleif::precision
{
    namespace
    {
        using Spawn = RE::BSTempEffectParticle* (*)(RE::TESObjectCELL*, float, const char*,
            const RE::NiMatrix3&, const RE::NiPoint3&, float, std::uint32_t, RE::NiAVObject*);
        Spawn original{};
        HMODULE precisionModule{};
        bool installed{};
        std::atomic<const RE::NiMatrix3*> handRotation{};
        std::mutex lock;
        const RE::NiPoint3* handPosition{};
        unsigned int weaponID{};
        bool swing{}, logged{};
        struct Entry {
            RE::NiPointer<RE::BSTempEffectParticle> particle;
            float age{};
            bool hidden{};
        };
        std::array<Entry, 24> entries{};

        RE::BSTempEffectParticle* ObserveSpawn(RE::TESObjectCELL* cell, float lifetime, const char* mesh,
            const RE::NiMatrix3& rotation, const RE::NiPoint3& position, float scale,
            std::uint32_t flags, RE::NiAVObject* target)
        {
            // Precision passes the collision parent's actual world fields by reference.
            // Two actors at identical coordinates still have different field addresses.
            const void* caller = _ReturnAddress();
            auto* effect = original(cell, lifetime, mesh, rotation, position, scale, flags, target);
            if (!effect || &rotation != handRotation.load()) return effect;
            MEMORY_BASIC_INFORMATION memory{};
            const bool fromPrecision = VirtualQuery(caller, &memory, sizeof(memory)) && memory.AllocationBase == precisionModule;
            std::scoped_lock guard(lock);
            if (!IsSwordTrail(handRotation.load(), handPosition, &rotation, &position, fromPrecision,
                    target != nullptr, flags, lifetime, scale)) return effect;
            swing = true;
            for (auto& entry : entries) {
                if (!entry.particle) {
                    entry.particle.reset(effect);
                    break;
                }
            }
            return effect;
        }
    }

    void Install()
    {
        precisionModule = GetModuleHandleW(L"Precision.dll");
        if (!precisionModule) return;
        const auto status = MH_Initialize();
        if (status == MH_OK || status == MH_ERROR_ALREADY_INITIALIZED) {
            const REL::Relocation<std::uintptr_t> spawn{ RELOCATION_ID(29219, 30072) };
            auto* address = reinterpret_cast<void*>(spawn.address());
            if (MH_CreateHook(address, reinterpret_cast<void*>(&ObserveSpawn),
                    reinterpret_cast<void**>(&original)) == MH_OK && MH_EnableHook(address) == MH_OK) {
                installed = true;
                SKSE::log::info("Precision trail integration ready for supported player weapon instances");
                return;
            }
        }
        SKSE::log::warn("Precision trail integration unavailable; both mods retain their visuals");
    }

    void Bind(RE::NiAVObject* hand, unsigned int weapon)
    {
        if (!installed) return;
        const auto* rotation = hand ? &hand->world.rotate : nullptr;
        if (handRotation.load() == rotation && weapon == weaponID) return;
        std::scoped_lock guard(lock);
        for (auto& entry : entries) {
            if (entry.hidden && entry.particle->particleObject)
                entry.particle->particleObject->SetAppCulled(false);
            entry = {};
        }
        swing = false;
        weaponID = weapon;
        handPosition = hand ? &hand->world.translate : nullptr;
        handRotation.store(rotation);
    }

    bool ConsumeSwing()
    {
        if (!installed) return false;
        std::scoped_lock guard(lock);
        return std::exchange(swing, false);
    }

    void Update(bool replacementVisible, float delta)
    {
        if (!installed) return;
        std::scoped_lock guard(lock);
        for (auto& entry : entries) {
            if (!entry.particle) continue;
            entry.age += delta;
            auto* root = entry.particle->particleObject.get();
            if (root && !entry.hidden && replacementVisible && !root->GetAppCulled()
                && root->GetObjectByName("TrailRoot")) {
                root->SetAppCulled(true);
                entry.hidden = true;
                if (!logged) {
                    SKSE::log::info("Replaced a verified Precision player weapon trail after the SHLEIF ribbon was posed");
                    logged = true;
                }
            }
            if ((entry.hidden && !root) || (!entry.hidden && entry.age > 0.65f)
                || entry.age > 10.5f) entry = {};
        }
    }
}

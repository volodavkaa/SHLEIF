#pragma once

#include <RE/Skyrim.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace shleif
{
    struct Blade
    {
        RE::NiPointer<RE::NiAVObject> reference;
        RE::NiPoint3 tip;
        RE::NiPoint3 base;
        const char* source;
    };

    inline bool DescendsFrom(const RE::NiAVObject* object, const RE::NiAVObject* ancestor)
    {
        for (; object; object = object->parent) {
            if (object == ancestor) {
                return true;
            }
        }
        return false;
    }

    inline RE::NiAVObject* EquippedModel(RE::PlayerCharacter& player, RE::NiNode& root,
        const RE::TESObjectWEAP& sword, bool twoHanded)
    {
        const auto& biped = player.GetBiped(false);
        if (!biped) {
            return nullptr;
        }

        const auto slot = twoHanded ? RE::BIPED_OBJECTS::kTwoHandMelee : RE::BIPED_OBJECTS::kOneHandSword;
        const auto& part = biped->objects[slot];
        if (part.item == &sword && DescendsFrom(part.partClone.get(), &root)) {
            return part.partClone.get();
        }

        if (const auto* hand = root.GetObjectByName("WEAPON")) {
            for (const auto& candidate : biped->objects) {
                if (candidate.item == &sword && DescendsFrom(candidate.partClone.get(), hand)) {
                    return candidate.partClone.get();
                }
            }
        }
        return nullptr;
    }

    inline bool IsFinite(const RE::NiPoint3& point)
    {
        return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
    }

    inline std::optional<Blade> MeasuredKitsune(RE::NiAVObject& model, std::string_view path)
    {
        // Local coordinates on the Katana draw shape. The base is the centre of a section
        // just above the guard. Match the shape and its stored bound before using these points.
        struct Measurement
        {
            std::string_view path;
            std::uint16_t vertices;
            RE::NiPoint3 center;
            float radius;
            RE::NiPoint3 tip;
            RE::NiPoint3 base;
        };
        const std::array measurements{
            Measurement{ R"(weapons\weathered_kitsune\weathered_kitsune_1h.nif)", 264,
                { 2.78293f, 42.4084f, -0.0932321f }, 34.0749f,
                { 7.34323f, 76.1768f, -0.0932308f }, { -0.115640f, 11.5f, -0.0932324f } },
            Measurement{ R"(weapons\fractured_kitsune\fractured_kitsune_2h.nif)", 297,
                { 4.34114f, 50.7287f, -0.0039588f }, 40.4661f,
                { 10.3469f, 90.7466f, -0.00395711f }, { -0.0646991f, 13.5f, -0.00395963f } }
        };
        const auto entry = std::ranges::find(measurements, path, &Measurement::path);
        if (entry == measurements.end()) {
            return std::nullopt;
        }
        auto* object = model.GetObjectByName("Katana");
        auto* shape = object ? object->AsTriShape() : nullptr;
        if (!shape || shape->GetTrishapeRuntimeData().vertexCount != entry->vertices) {
            return std::nullopt;
        }
        const auto& bound = shape->GetModelData().modelBound;
        if (std::abs(bound.radius - entry->radius) > 0.02f || (bound.center - entry->center).Length() > 0.02f) {
            return std::nullopt;
        }
        return Blade{ RE::NiPointer<RE::NiAVObject>(shape), entry->tip, entry->base, "measured Katana shape" };
    }

    inline float HalfCoordinate(std::uint16_t bits)
    {
        const int exponent = (bits >> 10) & 31;
        if (exponent == 31) {
            return std::numeric_limits<float>::quiet_NaN();
        }
        const int mantissa = bits & 1023;
        const float value = exponent == 0 ? std::ldexp(static_cast<float>(mantissa), -24)
            : std::ldexp(static_cast<float>(mantissa + 1024), exponent - 25);
        return (bits & 0x8000) ? -value : value;
    }

    inline void FindMeshTip(RE::NiAVObject& object, const RE::NiTransform& toModel, RE::NiPoint3& tip)
    {
        std::string name = object.name.c_str() ? object.name.c_str() : "";
        std::ranges::transform(name, name.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        if (object.GetFlags().any(RE::NiAVObject::Flag::kHidden) || name.starts_with("scb")
            || name.contains("scabbard") || name.contains("sheathe") || name.contains("blood")) {
            return;
        }
        if (auto* node = object.AsNode()) {
            for (auto& child : node->GetChildren()) {
                if (child) {
                    FindMeshTip(*child, toModel * child->local, tip);
                }
            }
            return;
        }

        auto* shape = object.AsTriShape();
        if (!shape || shape->GetType().get() != RE::BSGeometry::Type::kTriShape) {
            return;
        }
        const auto& data = shape->GetGeometryRuntimeData();
        const auto* renderer = data.rendererData;
        using Vertex = RE::BSGraphics::Vertex;
        if (!renderer || !renderer->rawVertexData || data.skinInstance
            || !renderer->vertexDesc.HasFlag(Vertex::VF_VERTEX)) {
            return;
        }
        const auto& descriptor = renderer->vertexDesc;
        std::uint64_t packed;
        std::memcpy(&packed, &descriptor, sizeof(packed));
        const auto stride = static_cast<std::size_t>(packed & 15) * 4;
        const bool full = descriptor.HasFlag(Vertex::VF_FULLPREC);
        if (stride < (full ? 16u : 8u)) {
            return;
        }

        const auto count = shape->GetTrishapeRuntimeData().vertexCount;
        for (std::size_t i = 0; i < count; ++i) {
            const auto* raw = renderer->rawVertexData + i * stride;
            RE::NiPoint3 position;
            if (full) {
                std::memcpy(&position, raw, sizeof(position));
            } else {
                std::uint16_t half[3];
                std::memcpy(half, raw, sizeof(half));
                position = { HalfCoordinate(half[0]), HalfCoordinate(half[1]), HalfCoordinate(half[2]) };
            }
            position = toModel * position;
            if (IsFinite(position) && position.y > tip.y && position.Length() < 500.0f) {
                tip = position;
            }
        }
    }

    inline std::optional<Blade> ResolveBlade(RE::NiAVObject* model, RE::NiNode& skeleton,
        const RE::TESObjectWEAP& sword)
    {
        const char* file = sword.GetModel();
        std::string path = file ? file : "";
        std::ranges::transform(path, path.begin(), [](unsigned char ch) {
            return ch == '/' ? '\\' : static_cast<char>(std::tolower(ch));
        });
        if (model) {
            if (auto measured = MeasuredKitsune(*model, path)) {
                return measured;
            }
        }
        if (auto* hand = skeleton.GetObjectByName("WEAPON")) {
            if (auto measured = MeasuredKitsune(*hand, path)) {
                return measured;
            }
        }
        if (!model) {
            return std::nullopt;
        }

        // Skyrim's standard third-person sword meshes extend forward along their local Y axis.
        RE::NiPoint3 tip{ 0.0f, 20.0f, 0.0f };
        FindMeshTip(*model, RE::NiTransform(), tip);
        if (tip.y <= 20.0f) {
            return std::nullopt;
        }
        return Blade{ RE::NiPointer<RE::NiAVObject>(model), tip, tip * 0.14f, "equipped mesh vertices" };
    }
}

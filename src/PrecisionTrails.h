#pragma once

namespace RE { class NiAVObject; }

namespace shleif::precision
{
    inline bool IsSwordTrail(const void* handRotation, const void* handPosition,
        const void* spawnRotation, const void* spawnPosition, bool fromPrecision,
        bool hasTarget, unsigned int flags, float lifetime, float scale)
    {
        return handRotation && handPosition && handRotation == spawnRotation && handPosition == spawnPosition
            && fromPrecision && !hasTarget && flags == 7 && lifetime == 10.f && scale == 1.f;
    }

    void Install();
    void Bind(RE::NiAVObject* hand, unsigned int weapon);
    bool ConsumeSwing();
    void Update(bool replacementVisible, float delta);
}

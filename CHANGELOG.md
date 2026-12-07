# 0.2.4 beta

- Keep the same trail through collider changes and early combo wind-up notifications.
- Hold the existing arc during short hit stops and transient blade reversals. Sustained recovery still ends sampling and lets the arc fade.

# 0.2.3 beta

- Renamed the mod to Swordwake - Dynamic Sword Trails.
- Standardized the MCM on English and added a refresh for the old menu name in existing saves.

# 0.2.2 beta

- Filter repeated attack annotations by event type so a duplicated swing notification cannot start a second trail in the same stroke.
- Wait for the actual next swing when an early combo wind-up arrives while the animation still reports the previous hit.
- Ship the DLL with relative source-location strings and normalize authoring metadata in the included Papyrus bytecode.

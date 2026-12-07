# Swordwake - Dynamic Sword Trails

Swordwake adds motion-tracked trails to the player's third-person right-hand sword and greatsword attacks in Skyrim Special Edition and Anniversary Edition. Choose **Silver Veil**, **Ember Arc** or **Rime Edge** in SkyUI's Mod Configuration Menu. Each style has its own ribbon, translucent wisps and particles. Power attacks leave a fuller arc and a longer afterglow. The selection is stored in the save.

## Installation

Install SKSE and Address Library for your exact game executable, SkyUI SE and the Microsoft Visual C++ x64 runtime. Install the SE-AE mod ZIP with MO2 or Vortex, enable `SHLEIF.esp` after `SkyUI_SE.esp`, and launch with SKSE. The ZIP starts at the game's Data level. Open **Mod Configuration → Swordwake** to choose the effect. The menu is in English across the supported game languages.

Upgrading from SHLEIF 0.2.2? Replace the earlier package in your mod manager. The existing plugin and script filenames preserve your saved trail selection, and Swordwake refreshes its menu entry when SkyUI registers it.

The SKSE plugin declares Skyrim runtimes 1.5.97, 1.6.1170, 1.6.1179 and 1.7.104. Gameplay testing of the preceding build took place in OmenRim on 1.5.97. The other runtime targets still need in-game confirmation. First-person attacks, left-hand swings and NPC attacks are outside the scope of this version.

Precision and ADXP/MCO are optional. Swordwake reads attack annotations and game state. With Precision present it attempts to hide the matching player's Precision ribbon once the Swordwake replacement is visible. Precision's global trail settings stay under the player's control. In-game testing of this beta with Precision trails enabled is pending.

## Build the DLL

Use Windows x64, Visual Studio 2022 with Desktop development with C++, a Windows SDK, CMake 3.24+, Git and Python 3. The PowerShell script fetches the revisions used for this release, installs the static-MD dependencies with vcpkg and configures CMake. Run from the repository root.

```powershell
./tools/configure.ps1
cmake --build build/plugin --config Release --target SHLEIF
```

The resulting DLL is at `build/plugin/Release/SHLEIF.dll`. Run the attack, particle and Precision identity checks from an **x64 Native Tools Command Prompt**.

```bat
cl /nologo /EHsc /std:c++20 /MD /Fobuild/playback.obj /Febuild/playback.exe tools/check_playback.cpp
build\playback.exe
```

## Build the game data

Pass `-Assets` to the configure script to include the nifly authoring tools. Install Python's Pillow package for texture baking. Set `$stage` to a staging directory before running these PowerShell commands.

```powershell
$stage = 'build/stage'
cmake --build build/plugin --config Release --target shleif-mesh shleif-motes shleif-blade-probe
python tools/make_menu.py $stage
foreach ($style in 'Silver','Ember','Rime') {
    foreach ($i in 0,1,2) {
        $name = if ($i -eq 0) { $style } else { "${style}Echo$i" }
        & build/plugin/Release/shleif-mesh.exe "$stage/meshes/SHLEIF/$name.nif" $i $style
    }
    & build/plugin/Release/shleif-motes.exe "$stage/meshes/SHLEIF/${style}Air.nif" $style
}
& build/plugin/Release/shleif-blade-probe.exe "$stage/meshes/SHLEIF/BladeProbe.nif" "$stage/textures/SHLEIF/BladeProbe.dds"
python tools/make_texture.py "$stage/textures/SHLEIF/Silver.dds"
python tools/make_element_textures.py "$stage/textures/SHLEIF"
```

Compile `src/papyrus/SHLEIF_Menu.psc` with a Skyrim-compatible Papyrus compiler, the TESV Papyrus flags and the Skyrim, SKSE and SkyUI source imports. Swordwake 0.2.3 was compiled with [Caprica 0.3.0](https://github.com/Orvid/Caprica/releases/tag/v0.3.0) in Skyrim mode from the `src/papyrus` directory. Place `SHLEIF_Menu.pex` in the staging directory's `Scripts` folder. Copy `src/SHLEIF.ini` and the Release DLL into `SKSE/Plugins`. For an exact set of filenames see `tools/package_release.py`, which also normalizes PEX authoring metadata and checks for local paths.

## Source and credits

This repository contains the plugin, Papyrus, game-data generators, editable texture inputs and playback tests. The separate source ZIP supplied with the GitHub release also contains the corresponding third-party library sources and patches. The installable mod is distributed separately.

Swordwake program code and build scripts are available under GPL-3.0-or-later, with the modding and linking permissions in `EXCEPTIONS.md`. See `COPYING.txt`. Original artwork is supplied as an authoring reference for these effects. Third-party components retain their own notices. The plugin uses CommonLibSSE-NG, commonlib-shared, MinHook, spdlog, fmt and DirectXTK. The model generators use nifly. SkyUI provides the MCM framework. Swordwake was developed with AI assistance, including code and original texture artwork.

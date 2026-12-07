# Third-party source

These are the revisions used to build Swordwake. `tools/configure.ps1` pins the repositories and selects the CommonLibSSE-NG overlay port for commonlib-shared. The separate release source ZIP includes the build inputs from these repositories under `third-party/` and the vcpkg source downloads under `third-party/downloads/`. See `SOURCE-SHA256SUMS.txt` within that ZIP for individual file hashes.

| Component | Upstream revision or version |
| --- | --- |
| CommonLibSSE-NG | [645723cf22c207e648db86b7170429eada48bad6](https://github.com/alandtse/CommonLibSSE-NG/tree/645723cf22c207e648db86b7170429eada48bad6) |
| MinHook | [c3fcafdc10146beb5919319d0683e44e3c30d537](https://github.com/TsudaKageyu/minhook/tree/c3fcafdc10146beb5919319d0683e44e3c30d537) |
| nifly (asset generation) | [108d7d6168aae5dbbc4bd7169b70fbdc8fa5f515](https://github.com/ousnius/nifly/tree/108d7d6168aae5dbbc4bd7169b70fbdc8fa5f515) |
| vcpkg and port recipes | [21a7edb096ded9ffae1d68b8268d4213fb7cc451](https://github.com/microsoft/vcpkg/tree/21a7edb096ded9ffae1d68b8268d4213fb7cc451) |
| commonlib-shared | [def5f6c93db28d20307d8e55a62118fc1c4f0b6c](https://github.com/libxse/commonlib-shared/tree/def5f6c93db28d20307d8e55a62118fc1c4f0b6c) |
| DirectXMath | jun2026 |
| DirectXTK | may2026, vcpkg port revision 2 |
| fmt | 12.2.1 |
| spdlog | 1.17.0 with the wchar and fmt features |
| rapidcsv | 9.09 |
| Xbyak | 7.28 |

The CommonLibSSE-NG sources are built for SE and AE with VR, IPO, the optional Xbyak trampoline and the optional hde64 patch-safety feature disabled. MinHook carries its own decoder source. The release uses the MSVC x64 toolchain and dynamically links the Windows/MSVC runtime. Skyrim, SKSE and SkyUI are installed separately at runtime, and their Papyrus imports are obtained independently to compile the MCM script.

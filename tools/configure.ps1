param([switch]$Assets)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $root
$deps = Join-Path $root 'build/deps'
New-Item -ItemType Directory -Path $deps -Force | Out-Null

function Invoke-Checked($program, [string[]]$arguments) {
    & $program @arguments
    if ($LASTEXITCODE) { throw "$program exited with $LASTEXITCODE" }
}
function Get-Pinned($name, $url, $revision) {
    $folder = Join-Path $deps $name
    if (!(Test-Path -LiteralPath $folder)) {
        Invoke-Checked git @('clone','--no-checkout',$url,$folder)
        Invoke-Checked git @('-C',$folder,'checkout','--detach',$revision)
    }
    $current = git -C $folder rev-parse HEAD
    if ($LASTEXITCODE -or $current -ne $revision) { throw "Expected $name at $revision in $folder" }
}
Get-Pinned 'CommonLibSSE-NG' 'https://github.com/alandtse/CommonLibSSE-NG.git' '645723cf22c207e648db86b7170429eada48bad6'
Get-Pinned 'minhook' 'https://github.com/TsudaKageyu/minhook.git' 'c3fcafdc10146beb5919319d0683e44e3c30d537'
Get-Pinned 'vcpkg' 'https://github.com/microsoft/vcpkg.git' '21a7edb096ded9ffae1d68b8268d4213fb7cc451'
if ($Assets) {
    Get-Pinned 'nifly' 'https://github.com/ousnius/nifly.git' '108d7d6168aae5dbbc4bd7169b70fbdc8fa5f515'
}
$vcpkg = Join-Path $deps 'vcpkg'
if (!(Test-Path "$vcpkg/vcpkg.exe")) { Invoke-Checked "$vcpkg/bootstrap-vcpkg.bat" @('-disableMetrics') }
$triplet = 'x64-windows-static-md'
$installed = Join-Path $deps 'installed'
Invoke-Checked "$vcpkg/vcpkg.exe" @('install','--classic','commonlib-shared','directxtk','directxmath','spdlog[wchar]','rapidcsv','xbyak',
    "--triplet=$triplet","--overlay-ports=$deps/CommonLibSSE-NG/cmake/ports","--x-install-root=$installed")
$buildAssets = if ($Assets) { 'ON' } else { 'OFF' }
Invoke-Checked cmake @('-S','.','-B','build/plugin','-G','Visual Studio 17 2022','-A','x64',
    "-DCMAKE_TOOLCHAIN_FILE=$vcpkg/scripts/buildsystems/vcpkg.cmake","-DVCPKG_INSTALLED_DIR=$installed",
    "-DVCPKG_TARGET_TRIPLET=$triplet",'-DVCPKG_MANIFEST_MODE=OFF','-DCOMMONLIB_PREBUILT=OFF',
    '-DCOMMONLIB_ENABLE_IPO=OFF','-DSKSE_SUPPORT_PATCH_SAFETY=OFF',"-DSHLEIF_BUILD_ASSETS=$buildAssets")

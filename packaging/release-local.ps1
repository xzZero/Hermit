# Local release build (owner policy 2026-12-10: every release through 0.2.0 is built and tested on
# this PC and published from the local build; L-811). It mirrors .github/workflows/release.yml step
# for step, under the same step names; packaging/tests/release-drift-tests.ps1 fails when the two
# drift apart. A change to either file updates the other in the same PR.
#
# Everything is written below -OutDir, a NEW folder outside every git checkout:
#   src\     the release commit, exported with git archive (as the runner's checkout); its dist\
#            gets the stages and assets, its cache\ and runtime\ the reims files
#   build\   the Release build
#   assets\  the four release assets, checked by verify-release.ps1
# Nothing is uploaded or published: the last step prints the `gh release create --draft` command.
#
# Deviations from release.yml (each named again at its step):
#   - Source: git archive of -Commit, not actions/checkout.
#   - Tests: the full ctest suite (owner policy: ctest 100 %), not release.yml's -R subset.
#   - QEMU: not a rebuild. qemu-manifest.json's provenance picks exactly one source (owner
#     2026-12-10): a runner pin takes -QemuArtifact, the runner artifact backed up in
#     <artifacts>\<run id>\ (the run one of source_runs; its SHA256SUMS is checked); a local
#     pin takes -QemuDir, the staged local build. The other parameter is refused.
#   - reims-ctl and reims-util: not a rebuild either; -ReimsTools, the reims-tools artifact of a
#     qemu-build.yml run (L-810), backed up like the QEMU artifact. The GPU option ROM and kexts:
#     the owner-approved read-only copy of the installed WSM 0.2.6 (-ReimsSource), the same bytes
#     as reims-vgpu's prebuilt files that release.yml takes. Every file pinned by SHA-256, the same
#     pins as release.yml's. Never run WSM-Setup here: a silent install rewrites the owner's WSM.
#   - Inno Setup: the per-user copy in -InnoDir (installed from the pinned installer), its ISCC.exe,
#     ISCmplr.dll and ISPP.dll pinned by SHA-256, not a fresh silent install.
#   - Signing: release.yml's sign job (environment release-signing) adds SHA256SUMS-<v>.txt.sig to
#     the draft. Nothing here signs; the last step prints the offline signing commands (L-115).
#   - The draft is not created, only printed.
#
# -DryRun runs every check (export, version, WebView2, configure, build, ctest, QEMU, reims, Inno
# Setup) and stops before packaging. Builds run at below-normal priority.
# Run it from cmd or Windows PowerShell 5.1, not pwsh (release.yml's PSModulePath note):
#   powershell -NoProfile -ExecutionPolicy Bypass -File packaging\release-local.ps1 -Version 0.1.0-alpha.2 -OutDir <new folder> -QemuArtifact <artifacts>\<run id>\qemu-reims-<rev> -ReimsTools <artifacts>\<run id>\reims-tools-<rev> -ReimsSource <WSM 0.2.6 copy> -InnoInstaller <downloaded innosetup-6.7.1.exe> -InnoDir <Inno Setup folder> -Strip <llvm-strip.exe> -Bash <Git bash.exe> -GplCache <GPL source cache folder> > <new folder>.log 2>&1
# With a local pin, -QemuDir <staged local QEMU folder> instead of -QemuArtifact.
param(
    [Parameter(Mandatory = $true)][string]$Version,
    [Parameter(Mandatory = $true)][string]$OutDir,
    [string]$Commit = 'HEAD',
    [string]$QemuArtifact,
    [string]$QemuDir,
    [string]$ReimsTools,
    [string]$ReimsSource,
    [string]$InnoDir,
    [string]$InnoInstaller,
    [string]$Strip,
    [string]$Bash,
    [string]$GplCache,
    [int]$Jobs = [Math]::Max(1, [int]([Environment]::ProcessorCount / 2)),
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
# Child processes (MSBuild, ctest, ISCC) inherit the below-normal class.
[Diagnostics.Process]::GetCurrentProcess().PriorityClass = 'BelowNormal'

# No machine-specific default: checked before anything is written. -GplCache is created if missing.
if (-not $InnoInstaller) { throw '-InnoInstaller is required: the downloaded Inno Setup installer (INNO_SETUP_URL below), checked against its pinned SHA-256' }
if (-not (Test-Path -LiteralPath $InnoInstaller -PathType Leaf)) { throw "-InnoInstaller $InnoInstaller does not exist" }
if (-not $GplCache) { throw '-GplCache is required: a folder outside every checkout that keeps the downloaded GPL source archives between releases' }
if (-not $ReimsSource) { throw '-ReimsSource is required: the read-only copy of the installed WSM 0.2.6 that holds the GPU option ROM and kexts' }
if (-not $InnoDir) { throw '-InnoDir is required: the per-user Inno Setup 6.7.1 folder installed from -InnoInstaller' }
if (-not $Strip) { throw '-Strip is required: llvm-strip.exe' }
if (-not $Bash) { throw '-Bash is required: Git for Windows bash.exe, for the bash tests' }

# Pinned inputs. release-drift-tests.ps1 checks the first two against release.yml's env.
# INNO_SETUP_URL: where -InnoInstaller came from.
$InnoSetupUrl = 'https://github.com/jrsoftware/issrc/releases/download/is-6_7_1/innosetup-6.7.1.exe'
$InnoSetupSha256 = '4d11e8050b6185e0d49bd9e8cc661a7a59f44959a621d31d11033124c4e8a7b0'
# What $InnoSetupSha256's installer puts in -InnoDir (/CURRENTUSER /PORTABLE=1), measured 2026-12-10.
$InnoFiles = [ordered]@{
    'ISCC.exe'    = 'eb6f4410c8db367a5f74127e8025ad2ccacc0afabbe783959d237df3050f97fb'
    'ISCmplr.dll' = '1a6ff68241e7f3b18543bb875283788913abbdd7b9d7403ac094598d044def7a'
    'ISPP.dll'    = '903729fce54ece07623c8eb795320614929ad2693d3b814e3da0ab23f9d494d2'
}

function Step([string]$Name) { Write-Host "==> $Name ($(Get-Date -Format 'HH:mm:ss'))" }
function Exec([string]$What, [scriptblock]$Cmd) {
    & $Cmd
    if ($LASTEXITCODE -ne 0) { throw "$What failed ($LASTEXITCODE)" }
}
function Assert-Sha256([string]$Path, [string]$Want) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { throw "missing $Path" }
    $got = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($got -ne $Want) { throw "SHA-256 mismatch for ${Path}: $got, pinned $Want" }
}
function PS51([string]$What, [string]$File, [object[]]$Arguments) {
    Exec $What { & powershell -NoProfile -ExecutionPolicy Bypass -File $File @Arguments }
}

# L-13 and the share policy: never write into a checkout (its dist\, cache\ or runtime\).
$root = Split-Path -Parent $PSScriptRoot
$OutDir = [IO.Path]::GetFullPath($OutDir)
if ((Test-Path -LiteralPath $OutDir) -and (Get-ChildItem -LiteralPath $OutDir -Force | Select-Object -First 1)) { throw "OutDir $OutDir is not empty: give a new folder" }
for ($d = $OutDir; $d; $d = Split-Path -Parent $d) {
    if (Test-Path -LiteralPath (Join-Path $d '.git')) { throw "OutDir $OutDir is inside the git checkout ${d}: give a folder outside every checkout" }
}
foreach ($tool in 'git', 'cmake', 'ctest') { if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) { throw "$tool is not on PATH" } }
$src = Join-Path $OutDir 'src'
$build = Join-Path $OutDir 'build'
$assets = Join-Path $OutDir 'assets'
New-Item -ItemType Directory -Force -Path $src | Out-Null

# Deviation: git archive of -Commit (committed files only, like a fresh checkout).
Step 'Check out source'
$sha = & git -C $root rev-parse --verify "$Commit^{commit}"
if ($LASTEXITCODE -ne 0 -or $sha -notmatch '^[0-9a-f]{40}$') { throw "unknown commit '$Commit'" }
$tar = Join-Path $OutDir 'src.tar'
Exec 'git archive' { git -C $root archive --format=tar -o $tar $sha }
Exec 'tar' { & "$env:SystemRoot\System32\tar.exe" -xf $tar -C $src }
Remove-Item -LiteralPath $tar
Write-Host "    commit $sha exported to $src"

Step 'Resolve version'
$cmake = [regex]::Match((Get-Content (Join-Path $src 'CMakeLists.txt') -Raw), 'project\(Hermit VERSION ([0-9.]+)').Groups[1].Value
$v = $Version
if ($v -notmatch '^[0-9A-Za-z][0-9A-Za-z._-]*$') { throw "Invalid version '$v'" }
if ($v -ne $cmake -and -not $v.StartsWith("$cmake-")) { throw "Version '$v' does not match CMakeLists.txt version '$cmake'" }
Write-Host "    version ok: $v vs CMake $cmake"

# release.yml runs it with pwsh; Windows PowerShell 5.1 runs it the same.
Step 'Obtain pinned WebView2 SDK'
PS51 'fetch-webview2.ps1' (Join-Path $src 'scripts\fetch-webview2.ps1') @('-Destination', (Join-Path $src 'third_party\webview2'))

# Deviation: WSM_TEST_BASH names this PC's bash (the runner finds C:\Program Files\Git).
# Deviation: WSM_VERSION_LABEL is the checked -Version, so the binaries show the installer's version.
Step 'Configure'
Exec 'configure' { cmake -S $src -B $build -G "Visual Studio 17 2022" -A x64 -DWSM_REQUIRE_BASH_TESTS=ON -DHERMIT_REQUIRE_RELEASE_KEY=ON "-DWSM_TEST_BASH=$Bash" "-DWSM_VERSION_LABEL=$v" }

# Deviation: -Jobs (half the cores by default) keeps the PC usable.
Step 'Build native targets'
Exec 'build' { cmake --build $build --config Release --parallel $Jobs }

# Deviation: the whole suite. It holds release.yml's subset, the packaging tests
# (hermit_packaging_tests, hermit_qemu_gate_tests, hermit_verify_release_tests, hermit_release_drift_tests)
# and fork_hygiene_check.
Step 'Run headless tests'
Exec 'ctest' { ctest --test-dir $build -C Release --output-on-failure }

# Deviation: no rebuild. The manifest's provenance picks the source: a runner pin's artifact
# (a source_runs run, checked against its SHA256SUMS) or a local pin's staged folder (-QemuDir,
# its file list gated too); then the ship gate on a stripped copy of qemu-system-x86_64.exe.
# build-release.ps1 gates the staged set again (-QemuDir before strip, -QemuExe after).
Step 'Build patched QEMU, reims-ctl and reims-util'
. (Join-Path $src 'packaging\stage-utils.ps1')
$qemu = Select-ReleaseQemu (Join-Path $src 'packaging') $Strip (Join-Path $OutDir 'qemu-gate-check') $QemuArtifact $QemuDir
Write-Host "    QEMU $qemu`: source and ship gate pass"

# Deviation: reims-ctl and reims-util from -ReimsTools (a qemu-build.yml reims-tools artifact)
# instead of the build step's output; the ROM and kexts from the approved read-only copy of the
# installed WSM 0.2.6 (L-811) instead of reims-vgpu's prebuilt folders. The same pins.
Step 'Take reims-ctl, reims-util and GPU files'
if (-not $ReimsTools) { throw 'give the reims-tools artifact of a qemu-build.yml run as -ReimsTools' }
$kexts = 'runtime\reims-ctl\prebuilt\kexts-4e1da2170113256f'
$ReimsFiles = [ordered]@{
    'cache\cargo\bin\reims-ctl.exe'  = '528b49e98b9ab19585d6bebfc5d463d0cace644dbd60eb6e7766e54f8c0f3d57'
    'cache\cargo\bin\reims-util.exe' = '6428f485e362fc7522b7f33def9e5aebf46263bc8713fea331a0a98a1acbb677'
    'runtime\reims-ctl\prebuilt\ReimsGraphics-4da5fbb5f7090a4f.rom' = '749434f87f562895548f60681cd4cd8bf6cc0d0e967ac2fea297674426709161'
    "$kexts\Graft.kext\Contents\Info.plist" = 'fa8533d5ec06430f3ede502e6f9e739e9c8c3f6b6909c46d854effe6028cbc7f'
    "$kexts\Graft.kext\Contents\MacOS\Graft" = '04a1d44c0c80c20a71f3a662c46b56a1732b8134f095fb2ac57ec790f72baf72'
    "$kexts\ReimsGraphics.kext\Contents\Info.plist" = 'ae0dafd3b6c36c24d1c92467d8203d76360eb6e4f6ad5c496167a21033b2c209'
    "$kexts\ReimsGraphics.kext\Contents\MacOS\ReimsGraphics" = 'd0277f202173dcecc35bce8aa2ec84cd9d53759a0fd34c26e913bcd65a191d50'
    "$kexts\RgfxGate.kext\Contents\Info.plist" = '7b78d915fab4d36e6cdb3f40aa2a6c1e7224f30158ee879af23451d2e6969992'
    "$kexts\RgfxGate.kext\Contents\MacOS\RgfxGate" = '90d8327eb2243b820dd90ce29e4be79a80516f3e6341137b76e9b575ea3d10eb'
}
$ReimsTools = (Resolve-Path -LiteralPath $ReimsTools).Path.TrimEnd('\')
$ReimsSource = (Resolve-Path -LiteralPath $ReimsSource).Path.TrimEnd('\')
$prebuilt = Join-Path $ReimsSource 'runtime\reims-ctl\prebuilt'
foreach ($f in Get-ChildItem -LiteralPath $prebuilt -Recurse -File -Force) {
    $rel = $f.FullName.Substring($ReimsSource.Length + 1)
    if (-not $ReimsFiles.Contains($rel)) { throw "unpinned file in ${prebuilt}: $rel" }
}
foreach ($rel in $ReimsFiles.Keys) {
    $from = if ($rel.StartsWith('cache\')) { Join-Path $ReimsTools (Split-Path -Leaf $rel) } else { Join-Path $ReimsSource $rel }
    Assert-Sha256 $from $ReimsFiles[$rel]
    $to = Join-Path $src $rel
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $to) | Out-Null
    Copy-Item -LiteralPath $from -Destination $to
    Assert-Sha256 $to $ReimsFiles[$rel]
}

# Deviation: the pinned per-user copy in -InnoDir instead of a silent install. The installer it
# came from (-InnoInstaller) is checked too.
Step 'Install Inno Setup (pinned)'
Assert-Sha256 $InnoInstaller $InnoSetupSha256
foreach ($n in $InnoFiles.Keys) { Assert-Sha256 (Join-Path $InnoDir $n) $InnoFiles[$n] }
$iscc = Join-Path $InnoDir 'ISCC.exe'

if ($DryRun) {
    Write-Host "DryRun: every check passed for $v at $sha; stopped before packaging. Output: $OutDir"
    exit 0
}

Step 'Make GPL source bundle'
PS51 'make-source-bundle.ps1' (Join-Path $src 'packaging\make-source-bundle.ps1') @('-Version', $v, '-CacheDir', $GplCache)

Step 'Package (QEMU ship gate) and build installer'
PS51 'build-release.ps1' (Join-Path $src 'packaging\build-release.ps1') @('-Version', $v, '-BinDir', (Join-Path $build 'bin\Release'), '-QemuDir', $qemu, '-Strip', $Strip, '-Iscc', $iscc)

Step 'Write checksums'
$dist = Join-Path $src 'dist'
$files = "Hermit-$v-win64.zip", "Hermit-Setup-$v.exe", "Hermit-$v-gpl-sources.zip"
$lines = foreach ($f in $files) {
    $p = Join-Path $dist $f
    if (-not (Test-Path -LiteralPath $p -PathType Leaf)) { throw "missing release asset $f" }
    '{0}  {1}' -f (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant(), $f
}
Set-Content -LiteralPath (Join-Path $dist "SHA256SUMS-$v.txt") -Value $lines -Encoding ASCII
Get-Content -LiteralPath (Join-Path $dist "SHA256SUMS-$v.txt")
New-Item -ItemType Directory -Path $assets | Out-Null
foreach ($f in $files + "SHA256SUMS-$v.txt") { Copy-Item -LiteralPath (Join-Path $dist $f) -Destination $assets }

# The alpha checklist's asset check, on the assets as they will be uploaded.
Step 'Verify release assets'
PS51 'verify-release.ps1' (Join-Path $src 'packaging\verify-release.ps1') @('-Dir', $assets, '-Tag', "v$v")

# Deviation: never uploads. The coordinator runs this command (owner approval per release).
Step 'Create draft release'
$notes = "Draft built locally by packaging/release-local.ps1 from $sha. Review the assets, docs/LEGAL.md sign-off and THIRD_PARTY_NOTICES.md before publishing. Hermit-$v-gpl-sources.zip is the corresponding source for the GPL/LGPL runtime components; see its SOURCES.txt. The sign job adds SHA256SUMS-$v.txt.sig; without it Hermit's updater does not offer this release."
$pre = if ($v -match '-') { ' --prerelease' } else { '' }
$list = ("Hermit-$v-win64.zip", "Hermit-Setup-$v.exe", "Hermit-$v-gpl-sources.zip", "SHA256SUMS-$v.txt" | ForEach-Object { '"{0}"' -f (Join-Path $assets $_) }) -join ' '
Write-Host "Assets ready in $assets. Not uploaded. Draft command (push $sha first):"
Write-Host "gh release create `"v$v`" $list --draft$pre --target $sha --title `"Hermit $v`" --notes `"$notes`""
# Deviation (L-115): no sign job here. Without SHA256SUMS-<v>.txt.sig no Hermit offers the update.
Write-Host "Then sign offline with the release private key (OpenSSL 3), on the PC that holds it:"
Write-Host "  openssl pkeyutl -sign -rawin -inkey <release-key.pem> -in SHA256SUMS-$v.txt -out sig.bin"
Write-Host "  base64 -w0 sig.bin > SHA256SUMS-$v.txt.sig && gh release upload `"v$v`" SHA256SUMS-$v.txt.sig"

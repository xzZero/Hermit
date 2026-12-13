# verify-release.ps1 against fake release assets built in a fresh temp folder: a good set passes,
# each broken set fails the check it breaks. Nothing outside the temp folder is created or deleted.
$ErrorActionPreference = 'Stop'
$packaging = Split-Path -Parent $PSScriptRoot
$repo = Split-Path -Parent $packaging
. (Join-Path $packaging 'stage-utils.ps1')
Add-Type -AssemblyName System.IO.Compression.FileSystem
$tmp = Join-Path ([IO.Path]::GetTempPath()) ('hermit-verify-release-tests-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $tmp | Out-Null
$failures = 0

$cmake = [regex]::Match((Get-Content -LiteralPath (Join-Path $repo 'CMakeLists.txt') -Raw), 'project\(Hermit VERSION ([0-9.]+)').Groups[1].Value
$good = "$cmake-alpha.99"

function Write-File([string]$path, [string]$text) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $path) | Out-Null
    [IO.File]::WriteAllText($path, $text)
}

try {
    # A stand-in hmt.exe with the ProductVersion the real one carries. verify-release.ps1 must
    # never run it (A2-7 L3): running it creates $ranMarker.
    $ranMarker = Join-Path $tmp 'fake-hermit-ran'
    function New-FakeHermit([string]$path, [string]$version) {
        Add-Type -OutputType ConsoleApplication -OutputAssembly $path -TypeDefinition `
            ("[assembly: System.Reflection.AssemblyInformationalVersion(""$version"")]`n" +
             "public static class P { public static void Main() { System.IO.File.WriteAllText(@""$ranMarker"", ""ran""); } }")
    }
    $hermitGood = Join-Path $tmp 'hermit-good.exe'; New-FakeHermit $hermitGood $good
    $hermitBad = Join-Path $tmp 'hermit-bad.exe'; New-FakeHermit $hermitBad '9.9.9'

    # The real manifest, with the stripped pin and the files pinned to the fake QEMU below.
    $qemuExe = [byte[]](1, 2, 3, 4)
    $kvmvapic = [byte[]](5, 6)
    $sha = { param([byte[]]$b) ([Security.Cryptography.SHA256]::Create().ComputeHash($b) | ForEach-Object { $_.ToString('x2') }) -join '' }
    $m = Get-Content -LiteralPath (Join-Path $packaging 'qemu-manifest.json') -Raw | ConvertFrom-Json
    $m.stripped_sha256 = & $sha $qemuExe
    $m.files = [pscustomobject]@{ 'share/kvmvapic.bin' = (& $sha $kvmvapic); 'bin/qemu-img.exe' = ('0' * 64) }
    # The fake pin is a runner pin: a real local pin's build records name the real QEMU, not this one.
    # It was built with the real pin's patches except the WHPX reset-state patch, so a bundle that
    # carries that patch must fail (security review FL1).
    $pinPatches = @(if ($m.provenance -eq 'local') { $m.local_pin.patches } else { $m.runner_pin.patches }) |
        Where-Object { $_.name -ne 'qemu-whpx-win10-reset-state.patch' }
    if ($m.provenance -eq 'local') { $m.provenance = 'runner'; $m.PSObject.Properties.Remove('local_pin'); $m | Add-Member source_runs @('1', '2') }
    $m | Add-Member -Force runner_pin ([pscustomobject]@{ patches = @($pinPatches) })
    $m.patches = @($pinPatches | ForEach-Object { $_.name })
    # verify-release.ps1 takes no override (A2-7 L1), so the tests run a copy of the packaging
    # folder whose qemu-manifest.json and release-key-pins.psd1 are the test ones.
    $copyRepo = Join-Path $tmp 'repo'
    $copy = Join-Path $copyRepo 'packaging'
    New-Item -ItemType Directory -Path $copy | Out-Null
    Copy-Item -LiteralPath (Join-Path $repo 'CMakeLists.txt') -Destination $copyRepo
    # The notices step compares LICENSES\third-party with the checkout's copy (L-802).
    Copy-Item -LiteralPath (Join-Path $repo 'LICENSES') -Destination $copyRepo -Recurse
    foreach ($f in 'verify-release.ps1', 'stage-utils.ps1', 'qemu-gate.ps1', 'make-source-bundle.ps1', 'source-map.txt', 'user-path.ps1', 'patches') {
        Copy-Item -LiteralPath (Join-Path $packaging $f) -Destination $copy -Recurse
    }
    $manifest = Join-Path $copy 'qemu-manifest.json'
    $m | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $manifest -Encoding ASCII
    $pinsFile = Join-Path $copy 'release-key-pins.psd1'
    # The real pins file parses and holds the 11 pins, each bound to its file (L-811, A2-7 L2).
    $real = Import-PowerShellDataFile -LiteralPath (Join-Path $packaging 'release-key-pins.psd1')
    if ($real.Count -ne 2 -or @($real['cache\cargo\bin\reims-ctl.exe']).Count -ne 3 -or
        @($real['runtime\reims-ctl\qemu\current\bin\libgnutls-30.dll']).Count -ne 8) {
        Write-Host 'FAIL release-key-pins.psd1 does not hold the 3 reims-ctl.exe and 8 libgnutls-30.dll pins'; $failures++
    }
    $revs = @([regex]::Matches((Get-Content -LiteralPath (Join-Path $packaging 'make-source-bundle.ps1') -Raw), "Rev = '([0-9a-f]{40})'") |
              ForEach-Object { $_.Groups[1].Value })
    # The fake archives all hold 'archive': the copy's make-source-bundle.ps1 pins that SHA-256 (A2-7 I3).
    $archiveText = 'archive'
    $copyBundle = Join-Path $copy 'make-source-bundle.ps1'
    [IO.File]::WriteAllText($copyBundle, ((Get-Content -LiteralPath $copyBundle -Raw) -replace "Sha256 = '[0-9a-f]{64}'", ("Sha256 = '" + (& $sha ([Text.Encoding]::ASCII.GetBytes($archiveText))) + "'")))
    # Two fake MSYS2 source packages, pinned in the copy's msys2-sources.lock (no -Msys2Lock, A2-7 L1).
    $srcPkgs = [ordered]@{ 'mingw-w64-aaa-1.0-1.src.tar.zst' = 'source a'; 'mingw-w64-bbb-2.0-1.src.tar.zst' = 'source b' }
    $msys2Lock = Join-Path $copy 'msys2-sources.lock'
    $lockLines = @('# fake') + @($srcPkgs.Keys | ForEach-Object { '{0}  {1}' -f (& $sha ([Text.Encoding]::ASCII.GetBytes($srcPkgs[$_]))), $_ })
    Set-Content -LiteralPath $msys2Lock -Value $lockLines -Encoding ASCII

    # Builds the four assets for version $v; $Package and $Bundle change the staged folders, $Assets
    # the asset folder after SHA256SUMS is written. Returns the asset folder. Beside it, installed\
    # is what the installer puts in {app}: the package, setup\user-path.ps1 and Inno's uninstaller;
    # $Installed changes it.
    function New-Release([string]$name, [string]$v = $good, [string]$hermit = $hermitGood,
                         [scriptblock]$Package = {}, [scriptblock]$Bundle = {}, [scriptblock]$Assets = {}, [scriptblock]$Installed = {}) {
        $base = Join-Path $tmp $name
        $pkg = Join-Path $base "stage\Hermit-$v-win64"
        $q = Join-Path $pkg 'runtime\reims-ctl\qemu\current'
        New-Item -ItemType Directory -Force -Path "$q\bin", "$q\share", "$pkg\bin" | Out-Null
        [IO.File]::WriteAllBytes("$q\bin\qemu-system-x86_64.exe", $qemuExe)
        [IO.File]::WriteAllBytes("$q\bin\qemu-img.exe", [byte[]](9))   # stripped after the gate: not pinned here
        [IO.File]::WriteAllBytes("$q\share\kvmvapic.bin", $kvmvapic)
        Copy-Item -LiteralPath $hermit -Destination "$pkg\bin\hmt.exe"
        foreach ($rel in @(Get-ReleaseNoticeFiles)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent (Join-Path $pkg $rel)) | Out-Null
            Copy-Item -LiteralPath (Join-Path $repo $rel) -Destination (Join-Path $pkg $rel)
        }
        foreach ($rel in @('licenses/GPL-SOURCES.txt', 'licenses/edk2-licenses.txt')) { Write-File (Join-Path $pkg $rel) 'notice' }
        Write-File "$pkg\ui\app.js" 'const password = form.password.value; // id_ed25519 api-token -----BEGIN'
        & $Package $pkg

        $src = Join-Path $base "stage\Hermit-$v-gpl-sources"
        New-Item -ItemType Directory -Force -Path "$src\patches", "$src\archives" | Out-Null
        Get-BundlePatchFiles (Join-Path $packaging 'patches') $manifest | ForEach-Object { Copy-Item -LiteralPath $_ -Destination "$src\patches\" }
        foreach ($r in $revs) { Write-File "$src\archives\x-$r.tar.gz" $archiveText }
        foreach ($n in $srcPkgs.Keys) { Write-File "$src\msys2-sources\$n" $srcPkgs[$n] }
        Copy-Item -LiteralPath (Join-Path $packaging 'source-map.txt') -Destination $src
        Write-File "$src\SOURCES.txt" ($revs -join "`r`n")
        & $Bundle $src

        $out = Join-Path $base 'assets'
        New-Item -ItemType Directory -Path $out | Out-Null
        [IO.Compression.ZipFile]::CreateFromDirectory($pkg, "$out\Hermit-$v-win64.zip", 'Optimal', $true)
        [IO.Compression.ZipFile]::CreateFromDirectory($src, "$out\Hermit-$v-gpl-sources.zip", 'Optimal', $true)
        Write-File "$out\Hermit-Setup-$v.exe" 'installer'
        $lines = foreach ($f in "Hermit-$v-win64.zip", "Hermit-Setup-$v.exe", "Hermit-$v-gpl-sources.zip") {
            '{0}  {1}' -f (Get-FileHash -LiteralPath "$out\$f" -Algorithm SHA256).Hash.ToLowerInvariant(), $f
        }
        Set-Content -LiteralPath "$out\SHA256SUMS-$v.txt" -Value $lines -Encoding ASCII
        & $Assets $out

        $inst = Join-Path $base 'installed'
        Copy-Item -LiteralPath $pkg -Destination $inst -Recurse
        New-Item -ItemType Directory -Path "$inst\setup" | Out-Null
        Copy-Item -LiteralPath (Join-Path $packaging 'user-path.ps1') -Destination "$inst\setup\"
        Write-File "$inst\unins000.exe" 'uninstaller'
        Write-File "$inst\unins000.dat" 'uninstall log'
        & $Installed $inst
        $out
    }

    # $fails: the check names (FAIL line prefixes) that must fail; none means every check passes.
    # $ci: the CI variable verify-release.ps1 sees (none by default, so the cases without
    # -installed skip the installer check even on a CI runner); -installed passes the release's
    # installed\ folder as -InstalledDir.
    function Expect([string]$name, [string]$dir, [string[]]$fails = @(), [string]$tag = "v$good", [string]$mustNotPrint = '', [string[]]$known = @(), [string]$pinFile = 'bin\lib.dll', [string]$ci = '', [switch]$installed) {
        $ErrorActionPreference = 'Continue'
        Set-Content -LiteralPath $pinsFile -Encoding ASCII -Value ("@{ '$pinFile' = @(" + (($known | ForEach-Object { "'$_'" }) -join ', ') + ') }')
        $inst = @(if ($installed) { '-InstalledDir', (Join-Path (Split-Path -Parent $dir) 'installed') })
        $saved = $env:CI
        $env:CI = $ci
        try {
            $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $copy 'verify-release.ps1') `
                -Dir $dir -Tag $tag @inst 2>&1 | Out-String
            $code = $LASTEXITCODE
        } finally { $env:CI = $saved }
        $failed = @([regex]::Matches($text, '(?m)^FAIL (\w+)') | ForEach-Object { $_.Groups[1].Value })
        $ok = (($failed | Sort-Object) -join ',') -eq (($fails | Sort-Object) -join ',') -and $code -eq [int][bool]$fails.Count
        if ($mustNotPrint -and $text.Contains($mustNotPrint)) { $ok = $false }
        if ($ok) { Write-Host "PASS $name" } else { Write-Host "FAIL $name (exit $code)`n$text"; $script:failures++ }
    }

    $goodDir = New-Release 'good'
    Expect 'good release passes' $goodDir
    # The installer check compares release.yml's install of the Setup exe with the zip's package.
    Expect 'good release with its install passes' $goodDir -installed -ci 'true'
    Expect 'CI without an install fails the installer check' $goodDir @('installer') -ci 'true'
    Expect 'install missing a package file fails' (New-Release 'imiss' -Installed { param($i) Remove-Item -LiteralPath "$i\bin\hmt.exe" }) @('installer') -installed
    Expect 'install with a changed file fails' (New-Release 'ichg' -Installed { param($i) Write-File "$i\ui\app.js" 'other' }) @('installer') -installed
    Expect 'install with an extra file fails' (New-Release 'iextra' -Installed { param($i) Write-File "$i\bin\extra.dll" 'x' }) @('installer') -installed
    Expect 'install with a changed user-path.ps1 fails' (New-Release 'ipath' -Installed { param($i) Write-File "$i\setup\user-path.ps1" 'x' }) @('installer') -installed
    Expect 'install without its uninstaller fails' (New-Release 'iunins' -Installed { param($i) Remove-Item -LiteralPath "$i\unins000.exe" }) @('installer') -installed
    $instToken = 'ghp_' + ('Z9y8X7w6V5' * 4).Substring(0, 36)
    Expect 'secret in the install fails, value not printed' (New-Release 'isecret' -Installed { param($i) Write-File "$i\unins000.dat" $instToken }) @('secrets') -installed -mustNotPrint $instToken

    # L-115: SHA256SUMS-<v>.txt.sig, when present, must verify with the copy's release-signing-key.txt
    # (a throwaway key made here, never the real one).
    $keyFile = Join-Path $copy 'release-signing-key.txt'
    Set-Content -LiteralPath $keyFile -Encoding ASCII -Value @('# test', 'none')
    Expect 'signature without a release key fails' (New-Release 'sigkey' -Assets { param($o) Write-File "$o\SHA256SUMS-$good.txt.sig" 'x' }) @('signature')
    $openssl = Get-OpenSsl3
    # On CI these cases must run: a runner without OpenSSL 3 fails instead of skipping them.
    if (-not $openssl -and $env:CI) { Write-Host 'FAIL signature verification cases: no OpenSSL 3 on this CI runner'; $failures++ }
    elseif (-not $openssl) { Write-Host 'SKIP signature verification cases: no OpenSSL 3 here (Git for Windows usr\bin has one)' }
    else {
        $k = Join-Path $tmp 'test-release-key.pem'; $kd = Join-Path $tmp 'test-release-key.der'
        if ((Invoke-Quiet $openssl @('genpkey', '-algorithm', 'ed25519', '-out', $k)) -ne 0 -or
            (Invoke-Quiet $openssl @('pkey', '-in', $k, '-pubout', '-outform', 'DER', '-out', $kd)) -ne 0) { throw 'openssl could not make a test key' }
        $der = [IO.File]::ReadAllBytes($kd)
        Set-Content -LiteralPath $keyFile -Encoding ASCII -Value (-join ($der[($der.Length - 32)..($der.Length - 1)] | ForEach-Object { $_.ToString('x2') }))
        # Signs $in into $o\SHA256SUMS-<v>.txt.sig as the sign job does: base64 of the raw signature.
        $sign = { param([string]$o, [string]$in)
            $bin = Join-Path $o 'sig.bin'
            if ((Invoke-Quiet $openssl @('pkeyutl', '-sign', '-rawin', '-inkey', $k, '-in', $in, '-out', $bin)) -ne 0) { throw 'openssl could not sign' }
            Write-File "$o\SHA256SUMS-$good.txt.sig" ([Convert]::ToBase64String([IO.File]::ReadAllBytes($bin)) + "`n")
            Remove-Item -LiteralPath $bin }
        Expect 'signed checksum file passes' (New-Release 'signed' -Assets { param($o) & $sign $o "$o\SHA256SUMS-$good.txt" })
        Expect 'signature of other bytes fails' (New-Release 'sigother' -Assets { param($o) & $sign $o "$o\Hermit-Setup-$good.exe" }) @('signature')
        Expect 'malformed signature fails' (New-Release 'sigbad' -Assets { param($o) Write-File "$o\SHA256SUMS-$good.txt.sig" 'abc' }) @('signature')
    }
    # A2-7 L1: the old test overrides are gone, so a run with one never passes.
    foreach ($o in @('-Manifest', $manifest), @('-KnownKeySha256', ('0' * 64)), @('-Msys2Lock', $msys2Lock)) {
        & { $ErrorActionPreference = 'Continue'
            $null = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $copy 'verify-release.ps1') -Dir $goodDir -Tag "v$good" @o 2>&1 }
        if ($LASTEXITCODE -eq 0) { Write-Host "FAIL override $($o[0]) is accepted"; $failures++ } else { Write-Host "PASS override $($o[0]) is refused" }
    }

    Expect 'checksum mismatch fails' (New-Release 'sum' -Assets { param($o) Add-Content -LiteralPath "$o\Hermit-Setup-$good.exe" 'x' }) @('checksums')
    Expect 'unlisted asset fails' (New-Release 'extra' -Assets { param($o) Write-File "$o\notes.txt" 'x' }) @('checksums')
    Expect 'missing SHA256SUMS fails' (New-Release 'nosums' -Assets { param($o) Remove-Item -LiteralPath "$o\SHA256SUMS-$good.txt" }) @('checksums')

    Expect 'unpinned QEMU fails the gate' (New-Release 'qemu' -Package { param($p) [IO.File]::WriteAllBytes("$p\runtime\reims-ctl\qemu\current\bin\qemu-system-x86_64.exe", [byte[]](9, 9)) }) @('package')
    Expect 'unpinned QEMU file fails' (New-Release 'qfile' -Package { param($p) Write-File "$p\runtime\reims-ctl\qemu\current\share\extra.rom" 'x' }) @('package')
    Expect 'changed QEMU firmware fails' (New-Release 'qfw' -Package { param($p) Write-File "$p\runtime\reims-ctl\qemu\current\share\kvmvapic.bin" 'x' }) @('package')

    $token = 'ghp_' + ('A1b2C3d4E5' * 4).Substring(0, 36)
    Expect 'GitHub token fails, value not printed' (New-Release 'ghp' -Package { param($p) Write-File "$p\ui\cfg.js" "t='$token'" }) @('secrets') -mustNotPrint $token
    $pat = 'github_pat_' + ('Zz9_' * 10)
    Expect 'fine-grained token fails, value not printed' (New-Release 'pat' -Package { param($p) Write-File "$p\ui\cfg.js" $pat }) @('secrets') -mustNotPrint $pat
    $key = "-----BEGIN OPENSSH PRIVATE KEY-----`n" + ('b3BlbnNzaC1rZXktdjEAAAAA' * 3)
    Expect 'private key block fails' (New-Release 'key' -Package { param($p) Write-File "$p\src\k.txt" $key }) @('secrets') -mustNotPrint 'b3BlbnNzaC1rZXktdjEA'
    # A published private key the package must carry (gnutls self-tests, reims-ctl's built-in LocalPolicy keys)
    # passes only when its whole block's SHA-256 (whitespace removed) is pinned; the key is never printed.
    $pub = "-----BEGIN PRIVATE KEY-----`n" + ('MIG2AgEAMBAGByqGSM49' * 3) + "`n-----END PRIVATE KEY-----"
    $pubSha = & $sha ([Text.Encoding]::ASCII.GetBytes(($pub -replace '\s', '')))
    Expect 'pinned published key block passes' (New-Release 'pub' -Package { param($p) Write-File "$p\bin\lib.dll" "x$pub`0y" }) -known $pubSha
    Expect 'unpinned key block fails' (New-Release 'pubno' -Package { param($p) Write-File "$p\bin\lib.dll" $pub }) @('secrets') -mustNotPrint 'MIG2AgEAMBAG'
    Expect 'pinned key block in another file fails' (New-Release 'pubmove' -Package { param($p) Write-File "$p\bin\other.dll" $pub }) @('secrets') -known $pubSha -mustNotPrint 'MIG2AgEAMBAG'
    Expect 'pinned key block passes at its package path' (New-Release 'pubsub' -Package { param($p) Write-File "$p\runtime\x\lib.dll" $pub }) -known $pubSha -pinFile 'runtime\x\lib.dll'
    Expect 'unknown key next to a pinned one fails' (New-Release 'pubmix' -Package { param($p) Write-File "$p\bin\lib.dll" ($pub + "`n" + $pub.Replace('MIG2', 'MIG3')) }) @('secrets') -known $pubSha -mustNotPrint 'MIG3AgEAMBAG'
    # A2-7 I1: UTF-16LE text at either byte alignment, encrypted PEM keys and PuTTY keys.
    $u16 = { param([string]$s, [int]$pad) ,[byte[]]((@(0) * $pad) + [Text.Encoding]::Unicode.GetBytes($s)) }
    Expect 'UTF-16LE token fails, value not printed' (New-Release 'u16' -Package { param($p) [IO.File]::WriteAllBytes("$p\bin\res.dll", (& $u16 "t=$token" 0)) }) @('secrets') -mustNotPrint $token
    Expect 'UTF-16LE token at an odd offset fails' (New-Release 'u16odd' -Package { param($p) [IO.File]::WriteAllBytes("$p\bin\res.dll", (& $u16 "t=$token" 1)) }) @('secrets')
    Expect 'UTF-16LE key block fails' (New-Release 'u16key' -Package { param($p) [IO.File]::WriteAllBytes("$p\bin\lib.dll", (& $u16 $pub 0)) }) @('secrets')
    Expect 'pinned UTF-16LE key block passes' (New-Release 'u16pin' -Package { param($p) [IO.File]::WriteAllBytes("$p\bin\lib.dll", (& $u16 $pub 0)) }) -known $pubSha
    $body = 'MIIFHzBJBgkqhkiG9w0BBQ0wPDAbBgkqhkiG9w0BBQwwDgQI' * 2
    Expect 'ENCRYPTED PRIVATE KEY block fails' (New-Release 'p8enc' -Package { param($p) Write-File "$p\k.pem" "-----BEGIN ENCRYPTED PRIVATE KEY-----`n$body`n" }) @('secrets') -mustNotPrint 'MIIFHzBJBgkq'
    $legacy = "-----BEGIN RSA PRIVATE KEY-----`r`nProc-Type: 4,ENCRYPTED`r`nDEK-Info: AES-128-CBC,0123456789ABCDEF0123456789ABCDEF`r`n`r`n$body`r`n"
    Expect 'Proc-Type: 4,ENCRYPTED key fails' (New-Release 'pemenc' -Package { param($p) Write-File "$p\k.pem" $legacy }) @('secrets') -mustNotPrint 'MIIFHzBJBgkq'
    Expect 'PuTTY key fails' (New-Release 'ppk' -Package { param($p) Write-File "$p\ui\k.txt" "PuTTY-User-Key-File-3: ssh-ed25519`nEncryption: none" }) @('secrets')
    Expect '.ppk file fails' (New-Release 'ppkname' -Package { param($p) Write-File "$p\deploy.ppk" 'k' }) @('secrets')
    Expect 'id_ed25519 file fails' (New-Release 'ssh' -Package { param($p) Write-File "$p\id_ed25519" 'k' }) @('secrets')
    Expect 'runtime\config fails' (New-Release 'cfg' -Package { param($p) Write-File "$p\runtime\config\api-token" 'k' }) @('secrets')
    Expect '.hermitconfig fails' (New-Release 'wcfg' -Package { param($p) Write-File "$p\.hermitconfig" 'k' }) @('secrets')
    Expect 'diagnostics file fails' (New-Release 'diag' -Package { param($p) Write-File "$p\WSM-diagnostics-20261209.txt" 'k' }) @('secrets')
    Expect 'secret in the source bundle fails' (New-Release 'srckey' -Bundle { param($s) Write-File "$s\patches\..\notes.txt" $token }) @('secrets')

    # The fake pin was built without the reset-state patch (see the manifest above, FL1).
    Expect 'reset-state patch the pin lacks in the bundle fails' (New-Release 'reset' -Bundle { param($s) Copy-Item -LiteralPath (Join-Path $packaging 'patches\qemu-whpx-win10-reset-state.patch') -Destination "$s\patches\" }) @('GPL')
    Expect 'missing Pascal patch fails' (New-Release 'pascal' -Bundle { param($s) Remove-Item -LiteralPath "$s\patches\metal2vulkan-pascal.patch" }) @('GPL')
    Expect 'missing reims-ctl patch fails' (New-Release 'rctl' -Bundle { param($s) Remove-Item -LiteralPath "$s\patches\reims-ctl-windows-arm64-tcg.patch" }) @('GPL')
    Expect 'SOURCES.txt without a pinned revision fails' (New-Release 'srcs' -Bundle { param($s) Write-File "$s\SOURCES.txt" 'nothing' }) @('GPL')
    Expect 'missing archive fails' (New-Release 'arch' -Bundle { param($s) Remove-Item -LiteralPath "$s\archives\x-$($revs[0]).tar.gz" }) @('GPL')
    Expect 'changed archive fails' (New-Release 'archx' -Bundle { param($s) Write-File "$s\archives\x-$($revs[5]).tar.gz" 'truncated' }) @('GPL')
    Expect 'missing firmware archive (seabios) fails' (New-Release 'archfw' -Bundle { param($s) Remove-Item -LiteralPath "$s\archives\x-$($revs[4]).tar.gz" }) @('GPL')
    Expect 'missing MSYS2 source package fails' (New-Release 'msys' -Bundle { param($s) Remove-Item -LiteralPath "$s\msys2-sources\mingw-w64-aaa-1.0-1.src.tar.zst" }) @('GPL')
    Expect 'changed MSYS2 source package fails' (New-Release 'msysx' -Bundle { param($s) Write-File "$s\msys2-sources\mingw-w64-bbb-2.0-1.src.tar.zst" 'other' }) @('GPL')
    Expect 'unpinned MSYS2 source package fails' (New-Release 'msyse' -Bundle { param($s) Write-File "$s\msys2-sources\mingw-w64-ccc-1-1.src.tar.zst" 'x' }) @('GPL')
    Expect 'missing source-map.txt fails' (New-Release 'smap' -Bundle { param($s) Remove-Item -LiteralPath "$s\source-map.txt" }) @('GPL')
    Expect 'changed source-map.txt fails' (New-Release 'smapx' -Bundle { param($s) Add-Content -LiteralPath "$s\source-map.txt" 'bin/x.dll | x | MIT | notice' }) @('GPL')

    Expect 'tag not matching CMakeLists.txt fails' (New-Release 'tagv' -v '9.9.9') @('version') -tag 'v9.9.9'
    Expect 'hmt.exe ProductVersion mismatch fails' (New-Release 'wver' -hermit $hermitBad) @('version')
    # The build carries the full tag version (WSM_VERSION_LABEL); the bare CMake number is a build without it.
    $hermitNum = Join-Path $tmp 'hermit-num.exe'; New-FakeHermit $hermitNum $cmake
    Expect 'hmt.exe ProductVersion without the tag suffix fails' (New-Release 'wnum' -hermit $hermitNum) @('version')
    $hermitOther = Join-Path $tmp 'hermit-other.exe'; New-FakeHermit $hermitOther "$cmake-alpha.98"
    Expect 'hmt.exe ProductVersion of another pre-release fails' (New-Release 'wother' -hermit $hermitOther) @('version')
    $noVer = Join-Path $tmp 'hermit-nover.exe'; New-FakeHermit $noVer ''
    Expect 'hmt.exe without ProductVersion fails' (New-Release 'wnover' -hermit $noVer) @('version')
    if (Test-Path -LiteralPath $ranMarker) { Write-Host 'FAIL verify-release.ps1 ran the downloaded hmt.exe'; $failures++ }
    else { Write-Host 'PASS the downloaded hmt.exe is never run' }

    Expect 'missing third-party notices fails' (New-Release 'notice' -Package { param($p) Remove-Item -LiteralPath "$p\THIRD_PARTY_NOTICES.md" }) @('notices')
    Expect 'missing DLL licence text fails' (New-Release 'dlllic' -Package { param($p) Remove-Item -LiteralPath "$p\LICENSES\third-party\qemu-libs\glib2\COPYING" }) @('notices')
    Expect 'missing firmware licence text fails' (New-Release 'fwlic' -Package { param($p) Remove-Item -LiteralPath "$p\LICENSES\third-party\firmware\seabios\COPYING.LESSER" }) @('notices')
    Expect 'changed licence text fails' (New-Release 'liclic' -Package { param($p) Set-Content -LiteralPath "$p\LICENSES\third-party\qemu-libs\zlib\LICENSE" 'x' }) @('notices')
    Expect 'missing LGPL-2.1 text fails' (New-Release 'lgpl21' -Package { param($p) Remove-Item -LiteralPath "$p\LICENSES\third-party\LGPL-2.1.txt" }) @('notices')
    Expect 'missing GPL-SOURCES.txt fails' (New-Release 'gplsrc' -Package { param($p) Remove-Item -LiteralPath "$p\licenses\GPL-SOURCES.txt" }) @('notices')
}
catch {
    Write-Host "FAIL unexpected error: $($_.Exception.Message)"
    $failures++
}
finally {
    Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue
}

if ($failures) { Write-Host "$failures verify-release check(s) failed"; exit 1 }
Write-Host 'All verify-release checks passed'
exit 0

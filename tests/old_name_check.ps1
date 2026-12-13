# Hermit 0.3.0 is a separate app: no trace of the earlier product name may remain in the public
# tree (file and folder names and file contents) or in the built programs. Fails on any hit.
# -Root: the source tree (a checkout or release-local's git archive); -BinDir: the folder with
# Hermit's built programs (optional).
param([string]$Root = (Split-Path $PSScriptRoot -Parent), [string]$BinDir = '')
$ErrorActionPreference = 'Stop'
# Built from parts so this file does not match itself.
$name = 'ws' + 'mac'
$rx = [regex]::new($name, 'IgnoreCase')

# The private paths: never exported to the public repository (the export uses this same list).
$private = @(
    '^docs/roadmap/', '^docs/superpowers/', '^docs/wsm-analysis/', '^docs/ui-options/',
    '^docs/release/[^/]*checklist[^/]*\.md$',
    '^docs/release/(0\.1|0\.2|alpha|beta)[^/]*$',
    '^AGENTS\.md$', '^CLAUDE\.md$'
)
# Allowed, with the reason. The QEMU patch is the hash-pinned corresponding source of the shipped
# QEMU (packaging/qemu-manifest.json); changing a byte of it breaks the GPL source match.
$allowed = @('^packaging/patches/qemu-usbdk-backend\.patch$')
# Not source: build output, caches and fetched SDKs inside a checkout.
$skipDirs = @('^\.git(/|$)', '^build/', '^dist/', '^cache/', '^runtime/', '^third_party/', '^toolchains/', '^out/', '/node_modules/')

$rootFull = (Resolve-Path -LiteralPath $Root).Path.TrimEnd('\')
$hits = New-Object System.Collections.Generic.List[string]
foreach ($f in Get-ChildItem -LiteralPath $rootFull -Recurse -File -Force) {
    $rel = $f.FullName.Substring($rootFull.Length + 1).Replace('\', '/')
    if ($skipDirs | Where-Object { $rel -match $_ }) { continue }
    if ($private | Where-Object { $rel -match $_ }) { continue }
    if ($allowed | Where-Object { $rel -match $_ }) { continue }
    if ($rx.IsMatch($rel)) { $hits.Add("path: $rel") }
    if ($f.Length -gt 20MB) { continue }
    $bytes = [IO.File]::ReadAllBytes($f.FullName)
    $text = [Text.Encoding]::UTF8.GetString($bytes)
    $m = $rx.Match($text)
    if ($m.Success) {
        $line = ($text.Substring(0, $m.Index) -split "`n").Count
        $hits.Add("text: ${rel}:$line")
    }
}
if ($BinDir) {
    $progs = 'hermitd.exe', 'HermitManager.exe', 'hermitdbg.exe', 'hermitlaunch.exe', 'hmt.exe'
    foreach ($p in $progs) {
        $file = Join-Path $BinDir $p
        if (-not (Test-Path -LiteralPath $file)) { $hits.Add("missing program: $file"); continue }
        $bytes = [IO.File]::ReadAllBytes($file)
        # ASCII/UTF-8 and UTF-16LE strings both.
        if ($rx.IsMatch([Text.Encoding]::GetEncoding(28591).GetString($bytes)) -or
            $rx.IsMatch([Text.Encoding]::Unicode.GetString($bytes)) -or
            $rx.IsMatch([Text.Encoding]::Unicode.GetString($bytes, 1, $bytes.Length - 1))) { $hits.Add("binary: $p") }
    }
}
if ($hits.Count) {
    $hits | ForEach-Object { "old_name_check: $_" }
    "old_name_check: $($hits.Count) hit(s)"
    exit 1
}
"old_name_check: clean"
exit 0

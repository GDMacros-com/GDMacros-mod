[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Package,
    [Parameter(Mandatory)][string]$OutputPath
)

$ErrorActionPreference = 'Stop'
$packageInfo = Get-Item -LiteralPath $Package
if ($packageInfo.Name -cne 'gdmacros.public.geode' -or
    $packageInfo.Length -lt 1 -or $packageInfo.Length -gt 16777216) {
    throw 'Expected a GD Macros package between 1 byte and 16 MiB.'
}

$zip = [IO.Compression.ZipFile]::OpenRead($packageInfo.FullName)
try {
    $metadata = $zip.GetEntry('mod.json')
    if (!$metadata -or $metadata.Length -gt 16384 -or !$zip.GetEntry('gdmacros.public.dll')) {
        throw 'Expected a packaged Windows mod with mod.json and gdmacros.public.dll.'
    }
    $reader = [IO.StreamReader]::new($metadata.Open())
    try { $mod = $reader.ReadToEnd() | ConvertFrom-Json } finally { $reader.Dispose() }
} finally { $zip.Dispose() }

$stableVersion = '^(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})$'
$geode = $mod.geode -creplace '^v', ''
if ($mod.id -cne 'gdmacros.public' -or $mod.version -cnotmatch ('^v' + $stableVersion.Substring(1)) -or
    $geode -cnotmatch $stableVersion -or $mod.gd.win -cnotmatch '^[0-9]+\.[0-9]+$') {
    throw 'Expected stable GD Macros metadata with Windows game and loader versions.'
}

$manifest = [ordered]@{
    id = $mod.id
    platform = 'win'
    version = $mod.version
    gd = $mod.gd.win
    geode = "v$geode"
    size = $packageInfo.Length
    sha256 = (Get-FileHash -LiteralPath $Package -Algorithm SHA256).Hash.ToLowerInvariant()
} | ConvertTo-Json -Compress

$keyPath = Join-Path $env:LOCALAPPDATA 'GDMacros/release-signing.dpapi'
$publicHeader = Get-Content -Raw (Join-Path $PSScriptRoot '../public/src/UpdateKey.hpp')
$key = [Security.Cryptography.ECDsa]::Create()
$privateBytes = [Security.Cryptography.ProtectedData]::Unprotect(
    [IO.File]::ReadAllBytes($keyPath), $null, 'CurrentUser'
)
try {
    $length = 0
    $key.ImportPkcs8PrivateKey($privateBytes, [ref]$length)
    $public = $key.ExportParameters($false)
    $coordinates = [Convert]::ToHexString([byte[]]($public.Q.X + $public.Q.Y)).ToLowerInvariant()
    if (!$publicHeader.Contains('"' + $coordinates + '"')) {
        throw 'The signing key does not match the public key in the mod.'
    }
    $data = [Text.Encoding]::UTF8.GetBytes($manifest)
    $signature = $key.SignData($data, 'SHA256', 'IeeeP1363FixedFieldConcatenation')
    $envelope = @{
        manifest = $manifest
        signature = [Convert]::ToHexString($signature).ToLowerInvariant()
    } | ConvertTo-Json -Compress
    [IO.File]::WriteAllText([IO.Path]::GetFullPath($OutputPath), $envelope)
} finally {
    [Array]::Clear($privateBytes)
    $key.Dispose()
}

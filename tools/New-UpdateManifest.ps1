[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Package,
    [Parameter(Mandatory)][string]$OutputPath
)

$ErrorActionPreference = 'Stop'
$packageInfo = Get-Item -LiteralPath $Package
switch -CaseSensitive ($packageInfo.Name) {
    'gdmacros.public.geode' {
        $platform = 'win'
        $binaries = @('gdmacros.public.dll')
    }
    'gdmacros.public-android.geode' {
        $platform = 'android'
        $binaries = @('gdmacros.public.android32.so', 'gdmacros.public.android64.so')
    }
    'gdmacros.public-ios.geode' {
        $platform = 'ios'
        $binaries = @('gdmacros.public.ios.dylib')
    }
    default { throw 'Expected a GD Macros release package for Windows, Android, or iOS.' }
}
if ($packageInfo.Length -lt 1 -or $packageInfo.Length -gt 16777216) {
    throw 'Expected a GD Macros package between 1 byte and 16 MiB.'
}

$zip = [IO.Compression.ZipFile]::OpenRead($packageInfo.FullName)
try {
    $metadataEntries = @($zip.Entries | Where-Object FullName -CEQ 'mod.json')
    if ($metadataEntries.Count -ne 1 -or $metadataEntries[0].Length -gt 16384) {
        throw 'Package must have exactly one valid mod.json.'
    }
    $metadata = $metadataEntries[0]
    $nativeEntries = @($zip.Entries | Where-Object FullName -Match '\.(dll|so|dylib)$')
    if ($nativeEntries.Count -ne $binaries.Count) {
        throw "Expected only the native binaries for $platform."
    }
    foreach ($binary in $binaries) {
        $entries = @($nativeEntries | Where-Object FullName -CEQ $binary)
        if ($entries.Count -ne 1 -or !$entries[0].Length) {
            throw "Package is missing a unique, nonempty $binary."
        }
    }
    $reader = [IO.StreamReader]::new($metadata.Open())
    try { $mod = $reader.ReadToEnd() | ConvertFrom-Json } finally { $reader.Dispose() }
} finally { $zip.Dispose() }

$stableVersion = '^(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})$'
$geode = $mod.geode -creplace '^v', ''
if ($mod.id -cne 'gdmacros.public' -or $mod.version -cnotmatch ('^v' + $stableVersion.Substring(1)) -or
    $geode -cnotmatch $stableVersion -or $mod.gd.$platform -cnotmatch '^[0-9]+\.[0-9]+$') {
    throw 'Expected stable GD Macros metadata with game and loader versions for the release platform.'
}

$manifest = [ordered]@{
    id = $mod.id
    platform = $platform
    version = $mod.version
    gd = $mod.gd.$platform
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

param([Parameter(Mandatory)][string]$AssetDirectory)

$ErrorActionPreference = 'Stop'
$metadata = Get-Content "$PSScriptRoot/../public/mod.json" -Raw | ConvertFrom-Json
$platforms = [ordered]@{
    win = @{ Repo = 'GDMMod-Windows'; Suffix = ''; Binaries = @{'gdmacros.public.dll' = 0x8664} }
    android = @{ Repo = 'GDMMod-Android'; Suffix = '-android'; Binaries = @{'gdmacros.public.android32.so' = 40; 'gdmacros.public.android64.so' = 183} }
    ios = @{ Repo = 'GDMMod-IOS'; Suffix = '-ios'; Binaries = @{'gdmacros.public.ios.dylib' = 0x0100000C} }
}

function Assert($Condition, [string]$Message) {
    if (!$Condition) { throw $Message }
}

function SignatureIsValid($Envelope, $Key) {
    $payload = [Text.Encoding]::UTF8.GetBytes($Envelope.manifest)
    $signature = [Convert]::FromHexString($Envelope.signature)
    $Key.VerifyData($payload, $signature, 'SHA256', 'IeeeP1363FixedFieldConcatenation')
}

function ManifestAccepts($Envelope, $Key, $Platform) {
    if (!(SignatureIsValid $Envelope $Key)) { return $false }
    $claims = $Envelope.manifest | ConvertFrom-Json
    $claims.id -eq $metadata.id -and $claims.platform -ceq $Platform -and
        $claims.gd -eq $metadata.gd.$Platform -and $claims.geode -eq "v$($metadata.geode)" -and
        $claims.version -eq $metadata.version
}

function PackageMatches($Envelope, $Package) {
    $claims = $Envelope.manifest | ConvertFrom-Json
    $hash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($Package)).ToLowerInvariant()
    $claims.size -eq $Package.Length -and $claims.sha256 -ceq $hash
}

$coordinates = [regex]::Match((Get-Content "$PSScriptRoot/../public/src/UpdateKey.hpp" -Raw), '"([0-9a-f]{128})"').Groups[1].Value
$public = [Security.Cryptography.ECParameters]::new()
$public.Curve = [Security.Cryptography.ECCurve+NamedCurves]::nistP256
$point = [Security.Cryptography.ECPoint]::new()
$point.X = [Convert]::FromHexString($coordinates.Substring(0, 64))
$point.Y = [Convert]::FromHexString($coordinates.Substring(64))
$public.Q = $point
$key = [Security.Cryptography.ECDsa]::Create($public)

try {
    $manifests = @{}
    $packages = @{}
    foreach ($platform in $platforms.Keys) {
        $target = $platforms[$platform]
        $suffix = $target.Suffix
        $path = (Resolve-Path "$AssetDirectory/gdmacros.public$suffix.geode").Path
        $packages[$platform] = [IO.File]::ReadAllBytes($path)
        $manifests[$platform] = Get-Content "$AssetDirectory/update-manifest$suffix.json" -Raw | ConvertFrom-Json
        $zip = [IO.Compression.ZipFile]::OpenRead($path)
        try {
            $reader = [IO.StreamReader]::new($zip.GetEntry('mod.json').Open())
            try { $mod = $reader.ReadToEnd() | ConvertFrom-Json } finally { $reader.Dispose() }
            Assert ($mod.id -eq $metadata.id -and $mod.version -eq $metadata.version -and
                $mod.geode -eq $metadata.geode -and $mod.gd.$platform -eq $metadata.gd.$platform) "Bad mod metadata for $platform"
            $entries = @($zip.Entries | Where-Object FullName -Match '\.(dll|so|dylib)$')
            Assert ($entries.Count -eq $target.Binaries.Count) "Unexpected native binaries for $platform"
            foreach ($entry in $entries) {
                Assert ($target.Binaries.ContainsKey($entry.FullName)) "Unexpected binary $($entry.FullName)"
                $memory = [IO.MemoryStream]::new()
                $stream = $entry.Open()
                try { $stream.CopyTo($memory); $binary = $memory.ToArray() } finally { $stream.Dispose(); $memory.Dispose() }
                switch ($platform) {
                    win {
                        Assert ([BitConverter]::ToUInt16($binary, 0) -eq 0x5A4D) 'Missing PE DOS signature'
                        $offset = [BitConverter]::ToInt32($binary, 60)
                        Assert ([BitConverter]::ToUInt32($binary, $offset) -eq 0x4550) 'Missing PE header'
                        $machine = [BitConverter]::ToUInt16($binary, $offset + 4)
                    }
                    android {
                        Assert ([BitConverter]::ToUInt32($binary, 0) -eq 0x464C457F) 'Missing ELF header'
                        $machine = [BitConverter]::ToUInt16($binary, 18)
                        Assert ($binary[4] -eq $(if ($machine -eq 183) { 2 } else { 1 })) 'Unexpected ELF class'
                    }
                    ios {
                        Assert ([BitConverter]::ToUInt32($binary, 0) -eq 0xFEEDFACFu) 'Missing Mach-O 64-bit header'
                        $machine = [BitConverter]::ToUInt32($binary, 4)
                    }
                }
                Assert ($machine -eq $target.Binaries[$entry.FullName]) "Unexpected architecture for $($entry.FullName)"
                $binaryText = [Text.Encoding]::Latin1.GetString($binary)
                $routes = [regex]::Matches($binaryText, 'https://github\.com/GDMacros-com/(GDMMod-[A-Za-z]+|GDMacros-mod)/releases').Value | Select-Object -Unique
                Assert (@($routes).Count -eq 1 -and $routes -ceq "https://github.com/GDMacros-com/$($target.Repo)/releases") "Wrong embedded updater route in $($entry.FullName)"
                Assert ($binaryText.Contains("update-manifest$suffix.json") -and $binaryText.Contains("gdmacros.public$suffix.geode")) "Wrong updater filenames in $($entry.FullName)"
                Write-Output "PASS $($entry.FullName) architecture and embedded release channel"
            }
        } finally { $zip.Dispose() }
    }

    foreach ($platform in $platforms.Keys) {
        foreach ($candidate in $platforms.Keys) {
            $same = $platform -eq $candidate
            Assert ((ManifestAccepts $manifests[$candidate] $key $platform) -eq $same) "Manifest matrix failed for $platform receiving $candidate"
            Assert ((PackageMatches $manifests[$platform] $packages[$candidate]) -eq $same) "Package matrix failed for $platform receiving $candidate"
        }
        $original = $manifests[$platform]
        $tamperedManifest = @{ manifest = $original.manifest + ' '; signature = $original.signature }
        $tamperedSignature = @{ manifest = $original.manifest; signature = '00' * 64 }
        $tamperedPackage = [byte[]]$packages[$platform].Clone()
        $tamperedPackage[0] = $tamperedPackage[0] -bxor 1
        Assert (!(ManifestAccepts $tamperedManifest $key $platform)) "Accepted changed $platform manifest"
        Assert (!(ManifestAccepts $tamperedSignature $key $platform)) "Accepted changed $platform signature"
        Assert (!(PackageMatches $original $tamperedPackage)) "Accepted changed $platform package"
        Write-Output "PASS $platform signed manifest and package cross-platform matrix plus tamper checks"
    }
} finally { $key.Dispose() }

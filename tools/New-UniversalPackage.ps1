[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Windows,
    [Parameter(Mandatory)][string]$Android,
    [Parameter(Mandatory)][string]$Ios,
    [Parameter(Mandatory)][string]$OutputDirectory
)

$ErrorActionPreference = 'Stop'
$paths = @($Windows, $Android, $Ios) | ForEach-Object { (Resolve-Path -LiteralPath $_).Path }
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
$names = @('gdmacros.public.geode', 'gdmacros.public-android.geode', 'gdmacros.public-ios.geode')
$destinations = @($names | ForEach-Object { Join-Path $out $_ })
foreach ($path in $destinations) {
    if ($paths -contains $path) { throw 'Choose an output directory separate from the input packages.' }
}

$binaries = @(
    @('gdmacros.public.dll'),
    @('gdmacros.public.android32.so', 'gdmacros.public.android64.so'),
    @('gdmacros.public.ios.dylib')
)
$archives = [Collections.Generic.List[IO.Compression.ZipArchive]]::new()
$temporary = [IO.Path]::GetTempFileName()
try {
    $metadata = $null
    for ($i = 0; $i -lt $paths.Count; $i++) {
        $archive = [IO.Compression.ZipFile]::OpenRead($paths[$i])
        $archives.Add($archive)
        $entry = $archive.GetEntry('mod.json')
        if (!$entry -or !$entry.Length -or $entry.Length -gt 16384) { throw "Invalid mod.json in $($paths[$i])" }
        $reader = [IO.StreamReader]::new($entry.Open())
        try { $json = $reader.ReadToEnd() } finally { $reader.Dispose() }
        $mod = $json | ConvertFrom-Json
        $normalized = ConvertTo-Json -InputObject $mod -Depth 20 -Compress
        if ($i -eq 0) {
            $metadata = $normalized
            if ($mod.id -cne 'gdmacros.public' -or !$mod.gd.win -or !$mod.gd.android -or !$mod.gd.ios) {
                throw 'Expected GD Macros metadata for Windows, Android, and iOS.'
            }
        } elseif ($metadata -cne $normalized) {
            throw 'All inputs must have identical mod.json metadata.'
        }
        foreach ($binary in $binaries[$i]) {
            $entries = @($archive.Entries | Where-Object FullName -CEQ $binary)
            if ($entries.Count -ne 1 -or !$entries[0].Length) { throw "Missing or duplicate $binary in $($paths[$i])" }
        }
    }

    [IO.File]::Copy($paths[0], $temporary, $true)
    $combined = [IO.Compression.ZipFile]::Open($temporary, [IO.Compression.ZipArchiveMode]::Update)
    try {
        for ($i = 1; $i -lt $archives.Count; $i++) {
            foreach ($binary in $binaries[$i]) {
                if ($combined.GetEntry($binary)) { throw "Windows input already contains $binary." }
                $inputStream = $archives[$i].GetEntry($binary).Open()
                try {
                    $outputStream = $combined.CreateEntry($binary).Open()
                    try { $inputStream.CopyTo($outputStream) } finally { $outputStream.Dispose() }
                } finally { $inputStream.Dispose() }
            }
        }
    } finally { $combined.Dispose() }
    if ((Get-Item -LiteralPath $temporary).Length -gt 16777216) { throw 'The combined package exceeds the updater size limit.' }

    [void][IO.Directory]::CreateDirectory($out)
    foreach ($path in $destinations) {
        [IO.File]::Copy($temporary, $path, $true)
        Write-Output $path
    }
} finally {
    foreach ($archive in $archives) { $archive.Dispose() }
    Remove-Item -LiteralPath $temporary -Force
}

$ErrorActionPreference = 'Stop'
$directory = Join-Path $env:RUNNER_TEMP 'gdmacros-updater-tests'
New-Item -ItemType Directory -Force $directory | Out-Null
$channelTest = (Resolve-Path tests/release-channel.cpp).Path
$channels = @(
    @{ Define = 'WINDOWS'; Repo = 'Windows'; Platform = 'win'; Suffix = '' }
    @{ Define = 'ANDROID'; Repo = 'Android'; Platform = 'android'; Suffix = '-android' }
    @{ Define = 'IOS'; Repo = 'IOS'; Platform = 'ios'; Suffix = '-ios' }
)
foreach ($channel in $channels) {
    $defines = @(
        "/DGEODE_IS_$($channel.Define)"
        ('/DEXPECTED_REPOSITORY="GDMMod-' + $channel.Repo + '"')
        ('/DEXPECTED_PLATFORM="' + $channel.Platform + '"')
        ('/DEXPECTED_SUFFIX="' + $channel.Suffix + '"')
    )
    clang-cl /nologo /std:c++latest /Zs $channelTest @defines
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
$payload = '{"version":"v0.1.7","id":"gdmacros.public"}'
$key = [Security.Cryptography.ECDsa]::Create([Security.Cryptography.ECCurve+NamedCurves]::nistP256)
try {
    $parameters = $key.ExportParameters($false)
    $publicBytes = [byte[]]($parameters.Q.X + $parameters.Q.Y)
    $signature = $key.SignData([Text.Encoding]::UTF8.GetBytes($payload), 'SHA256', 'IeeeP1363FixedFieldConcatenation')
    [IO.File]::WriteAllText("$directory/payload", $payload)
    [IO.File]::WriteAllText("$directory/key", [Convert]::ToHexString($publicBytes))
    [IO.File]::WriteAllText("$directory/signature", [Convert]::ToHexString($signature))
} finally { $key.Dispose() }
$test = (Resolve-Path tests/update-core.cpp).Path
$core = (Resolve-Path public/src/UpdateCore.cpp).Path
Push-Location $directory
try {
    clang-cl /nologo /std:c++latest /EHsc /O2 $test $core /Feupdate-core.exe bcrypt.lib
} finally { Pop-Location }
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& "$directory/update-core.exe" "$directory/payload" "$directory/key" "$directory/signature"
exit $LASTEXITCODE

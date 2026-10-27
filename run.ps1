param(
    [switch]$BuildOnly,
    [Parameter(ValueFromRemainingArguments = $true)][string[]]$AppArgs
)
$ErrorActionPreference = 'Stop'
$projectDir = $PSScriptRoot
$buildDir = Join-Path $projectDir 'build'
cmake -S $projectDir -B $buildDir -DBUILD_TESTING=ON
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cmake --build $buildDir --config Release --parallel 2
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
if ($BuildOnly) { exit 0 }
$qtCache = Get-Content (Join-Path $buildDir 'CMakeCache.txt') -Raw
$qtMatch = [regex]::Match($qtCache, '(?m)^Qt6_DIR:PATH=(.+)$')
if ($qtMatch.Success) {
    $qtDir = $qtMatch.Groups[1].Value.Trim()
    $qtRoot = [IO.Path]::GetFullPath((Join-Path $qtDir '../../..'))
    $qtBin = Join-Path $qtRoot 'bin'
    if (Test-Path $qtBin) { $env:PATH = $qtBin + [IO.Path]::PathSeparator + $env:PATH }
}
$exe = Join-Path $buildDir 'Release\gikey.exe'
if (-not (Test-Path $exe)) { $exe = Join-Path $buildDir 'gikey.exe' }
$inspect = @('--doctor','--check-config','--probe','--fixture','--demo','--render-demo','--render-settings','--help','-h','--quit-running')
if (@($AppArgs | Where-Object { $_ -in $inspect }).Count -gt 0) {
    & $exe @AppArgs | Out-Host
    exit $LASTEXITCODE
}
# Run from a stable, deployed folder, so the next linker invocation never tries
# to overwrite the executable of a live Windows process.
$localRoot = Join-Path $env:LOCALAPPDATA 'gikey'
$staging = Join-Path $localRoot ('staging\' + [guid]::NewGuid().ToString('N'))
$runtime = Join-Path $localRoot 'local-run'
New-Item -ItemType Directory -Force $staging | Out-Null
try {
    Copy-Item $exe -Destination (Join-Path $staging 'gikey.exe')
    Copy-Item (Join-Path $projectDir 'config.toml') -Destination $staging
    windeployqt --release --no-translations (Join-Path $staging 'gikey.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Qt deployment failed; existing app is still running.' }
    & (Join-Path $staging 'gikey.exe') --check-config --config (Join-Path $projectDir 'config.toml') @AppArgs | Out-Host
    if ($LASTEXITCODE -ne 0) { throw 'Configuration validation failed; existing app is still running.' }
    & (Join-Path $staging 'gikey.exe') --quit-running | Out-Host
    if ($LASTEXITCODE -ne 0) { throw 'Could not stop the existing Gikey safely.' }
    New-Item -ItemType Directory -Force $runtime | Out-Null
    Copy-Item (Join-Path $staging '*') -Destination $runtime -Recurse -Force
    & (Join-Path $runtime 'gikey.exe') --replace --config (Join-Path $projectDir 'config.toml') @AppArgs | Out-Host
    exit $LASTEXITCODE
} finally {
    Remove-Item $staging -Recurse -Force -ErrorAction SilentlyContinue
}

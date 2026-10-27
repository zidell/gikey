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
$exe = Join-Path $buildDir 'Release\gikey.exe'
if (-not (Test-Path $exe)) { $exe = Join-Path $buildDir 'gikey.exe' }
& $exe @AppArgs | Out-Host
exit $LASTEXITCODE

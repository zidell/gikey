param(
    [switch]$BuildOnly,
    [switch]$Test,
    [string]$QtRoot,
    [Parameter(ValueFromRemainingArguments = $true)][string[]]$AppArgs
)
$ErrorActionPreference = 'Stop'
$projectDir = $PSScriptRoot
$buildDir = Join-Path $projectDir 'build'
$configureArgs = @('-S', $projectDir, '-B', $buildDir, '-DBUILD_TESTING=ON')
if ($QtRoot) { $configureArgs += "-DCMAKE_PREFIX_PATH=$QtRoot" }
cmake @configureArgs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cmake --build $buildDir --config Release --parallel 2
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
$qtCache = Get-Content (Join-Path $buildDir 'CMakeCache.txt') -Raw
$qtMatch = [regex]::Match($qtCache, '(?m)^Qt6_DIR:PATH=(.+)$')
if ($qtMatch.Success) {
    $qtDir = $qtMatch.Groups[1].Value.Trim()
    $qtRoot = [IO.Path]::GetFullPath((Join-Path $qtDir '../../..'))
    $qtBin = Join-Path $qtRoot 'bin'
    if (Test-Path $qtBin) { $env:PATH = $qtBin + [IO.Path]::PathSeparator + $env:PATH }
}
if ($Test) {
    ctest --test-dir $buildDir -C Release --output-on-failure
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
if ($BuildOnly) { exit 0 }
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
    # Windows command-line quoting; keep paths with spaces and literal quotes.
    $quoteArg = { param([string]$value)
        '"' + [regex]::Replace([regex]::Replace($value, '(\\*)"', '$1$1\"'), '(\\+)$', '$1$1') + '"'
    }
    $launchArgs = @('--replace', '--config', (Join-Path $projectDir 'config.toml')) + @($AppArgs | Where-Object { $null -ne $_ })
    $commandLine = ($launchArgs | ForEach-Object { & $quoteArg $_ }) -join ' '
    # Explorer owns the launch, outside the agent's Windows job object.
    $shortcut = Join-Path $runtime 'Gikey.lnk'
    $shell = New-Object -ComObject WScript.Shell
    $link = $shell.CreateShortcut($shortcut)
    $link.TargetPath = Join-Path $runtime 'gikey.exe'
    $link.Arguments = $commandLine
    $link.WorkingDirectory = $runtime
    $link.WindowStyle = 7
    $link.Save()
    Start-Process explorer.exe -ArgumentList ('"' + $shortcut + '"')
    $started = $null
    for ($attempt = 0; $attempt -lt 100; $attempt++) {
        $started = Get-Process gikey -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq (Join-Path $runtime 'gikey.exe') } | Select-Object -First 1
        if ($started) { break }
        Start-Sleep -Milliseconds 100
    }
    if (-not $started) { throw 'Explorer did not start Gikey; inspect the app log.' }
    Write-Host "Gikey running: PID $($started.Id) · $runtime"
} finally {
    $resolvedStaging = [IO.Path]::GetFullPath($staging)
    $stagingRoot = [IO.Path]::GetFullPath((Join-Path $localRoot 'staging')) + [IO.Path]::DirectorySeparatorChar
    if (-not $resolvedStaging.StartsWith($stagingRoot, [StringComparison]::OrdinalIgnoreCase)) { throw 'Staging cleanup path is outside the deployment staging directory.' }
    Remove-Item -LiteralPath $resolvedStaging -Recurse -Force -ErrorAction SilentlyContinue
}

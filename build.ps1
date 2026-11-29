$ErrorActionPreference = "Stop"

$cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (-not $cmake) {
    $installed = "C:\Program Files\CMake\bin\cmake.exe"
    if (Test-Path -LiteralPath $installed -PathType Leaf) {
        $cmake = $installed
    }
}
if (-not $cmake) {
    throw "CMake is not installed or is not on PATH."
}

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$build = Join-Path $root "build"

& $cmake -S $root -B $build -A x64
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& $cmake --build $build --config Release
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host ("Installed into " + (Join-Path $env:LOCALAPPDATA "victory" | Join-Path -ChildPath "mods") + ": gta6-mod-sdk.dll (host) and the gta6-mod-sdk folder (mods, log)")

param(
    [string]$Victory = (Join-Path (Split-Path -Parent $PSScriptRoot) "victory.exe"),
    [string]$Game = (Join-Path (Split-Path -Parent $PSScriptRoot) "game_scarlett_master.exe"),
    # Build every shader before the game starts (VIctory's --preload). Needed once after a
    # VIctory or GPU driver update; the result is kept. Skip/Esc in its window starts the game.
    [switch]$Preload
)

$ErrorActionPreference = "Stop"

foreach ($file in @($Victory, $Game)) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
        throw "Required file not found: $file"
    }
}

# VIctory loads the SDK host itself from its mods folder (build.ps1 installs it there), at every
# start: this script only adds the settings the overlay needs.
$hostDll = Join-Path $env:LOCALAPPDATA "victory\mods\gta6-mod-sdk.dll"
if (-not (Test-Path -LiteralPath $hostDll -PathType Leaf)) {
    throw "The SDK host is not installed ($hostDll). Run build.ps1 first."
}

$extra = @()
if ($Preload) {
    $extra += "--preload"
}

# Frame generation off: its proxy swap chain hides the back buffer the overlay draws into.
& $Victory play $Game @extra `
    --no-framegen-ready `
    --set "VICTORY_FRAMEGEN=0" `
    --set "VICTORY_FSR_FRAMEGEN=0" `
    --set "VICTORY_FRAMEGEN_X=0"
exit $LASTEXITCODE

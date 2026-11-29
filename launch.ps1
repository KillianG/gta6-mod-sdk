param(
    [string]$Victory = (Join-Path (Split-Path -Parent $PSScriptRoot) "victory.exe"),
    [string]$Game = (Join-Path (Split-Path -Parent $PSScriptRoot) "game_scarlett_master.exe"),
    [string]$HostDll = (Join-Path $PSScriptRoot "build\Release\VictoryModHost.dll"),
    # Build every shader before the game starts (VIctory's --preload). Needed once after a
    # VIctory or GPU driver update; the result is kept. Skip/Esc in its window starts the game.
    [switch]$Preload
)

$ErrorActionPreference = "Stop"

foreach ($file in @($Victory, $Game, $HostDll)) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
        throw "Required file not found: $file"
    }
}

$extra = @()
if ($Preload) {
    $extra += "--preload"
}

& $Victory play $Game @extra `
    --no-framegen-ready `
    --set "VICTORY_FRAMEGEN=0" `
    --set "VICTORY_FSR_FRAMEGEN=0" `
    --set "VICTORY_FRAMEGEN_X=0" `
    --set "VICTORY_MFG_UNLOCKER_DLL=$HostDll"
exit $LASTEXITCODE

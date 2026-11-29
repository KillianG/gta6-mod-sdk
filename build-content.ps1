$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$go = "C:\Program Files\Go\bin\go.exe"
if (-not (Test-Path -LiteralPath $go -PathType Leaf)) {
    $go = (Get-Command go -ErrorAction SilentlyContinue).Source
}
if (-not $go) {
    throw "Go is not installed or is not on PATH."
}

$build = Join-Path $root "build"
if (-not (Test-Path -LiteralPath $build -PathType Container)) {
    New-Item -ItemType Directory -Path $build | Out-Null
}

& $go build -trimpath -o (Join-Path $build "victory-content.exe") ".\tools\victory-content"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Content tool: $build\victory-content.exe"

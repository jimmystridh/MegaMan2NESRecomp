# ROM-free Windows release of Mega Man 2 (cycle backend, all preloaded mods). No publishing.
param([string]$Rom, [string]$BuildDir='build_release', [string]$EngineRoot, [string]$RecompUi, [switch]$SkipBuild)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
if (-not $EngineRoot) { $EngineRoot=Join-Path $root 'nesrecomp' }
if (-not $RecompUi) { $RecompUi=Join-Path $root 'recomp-ui' }
if (-not $Rom) {
    $images=@(Get-ChildItem -LiteralPath $root -File | Where-Object { $_.Extension -ieq '.nes' })
    if ($images.Count -eq 1) { $Rom=$images[0].FullName }
}
& (Join-Path $EngineRoot 'tools/package_cycle_windows.ps1') -ProjectRoot $root -Target 'MegaMan2Recomp' -Title 'Mega Man 2' -BuildDir $BuildDir -Rom $Rom -EngineRoot $EngineRoot -RecompUi $RecompUi -SkipBuild:$SkipBuild -GameNotes 'Mods: Adaptive Fit Widescreen (on), Proto Man (off; needs your supported PNG and Mega Man 4 ROM), Slide and Charge Shot (need your Mega Man 4 ROM), Reduce Slowdown (on), No Sprite Flicker (on), Replay capture (on).'

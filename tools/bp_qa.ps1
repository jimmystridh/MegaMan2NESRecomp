# Run one backports route natively and interpreter-only (parity) with the features on.
#   tools/bp_qa.ps1 -Route tests/routes/bp/slide_metal.route -Features slide,charge [-Exe build\MegaMan2Recomp.exe] [-NoInterp]
param([string]$Route, [string[]]$Features = @(), [string]$Exe = 'build\MegaMan2Recomp.exe', [string]$Out = '', [switch]$NoInterp,
      [string]$Mm4 = 'F:\Projects\nesrecomp\_donor\Mega Man 4 (USA).nes')
$py = 'C:\Users\Matthew\AppData\Local\Programs\Python\Python312\python.exe'
$env:SDL_VIDEODRIVER = 'dummy'
if (-not $Out) { $Out = "qa\bp\" + [IO.Path]::GetFileNameWithoutExtension($Route) }
New-Item -ItemType Directory -Force $Out | Out-Null
$a = @('tools/qa_route.py', $Route, '--exe', $Exe, '--out', $Out)
if ($NoInterp) { $a += '--no-interp' }
if ($Features.Count) {
    $a += "--extra=--mm4-rom"; $a += "--extra=$Mm4"
    foreach ($f in $Features) { $a += "--extra=--$f"; $a += "--extra=on" }
    $a += "--extra=--mm2bp-log"; $a += "--extra=$((Resolve-Path $Out).Path)\bp.log"
}
& $py @a

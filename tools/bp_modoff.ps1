# Mod-off identity: every listed route's per-frame hashes must be byte-identical between the stock build (-Base, built
# from master without the backports) and this build with every backport off.
param([string]$Base = 'build_base\MegaMan2Recomp.exe', [string]$Exe = 'build\MegaMan2Recomp.exe',
      [string[]]$Routes = @('stage_heat','stage_air','stage_wood','stage_bubble','stage_quick','stage_flash','stage_metal','stage_crash',
                            'wily_1','wily_2','wily_3','wily_4','wily_5','wily_6'))
$py = 'C:\Users\Matthew\AppData\Local\Programs\Python\Python312\python.exe'
$env:SDL_VIDEODRIVER = 'dummy'
$bad = 0
foreach ($r in $Routes) {
    if (-not (Test-Path "qa_base\$r\native.hash")) { & $py tools/qa_route.py "tests/routes/$r.route" --exe $Base --out "qa_base\$r" --no-interp | Out-Null }
    & $py tools/qa_route.py "tests/routes/$r.route" --exe $Exe --out "qa_off\$r" --no-interp | Out-Null
    $a = (Get-FileHash "qa_base\$r\native.hash").Hash; $b = (Get-FileHash "qa_off\$r\native.hash").Hash
    $ok = if ($a -eq $b) { 'IDENTICAL' } else { $bad++; 'DIFFERENT' }
    "{0,-12} {1} {2}" -f $r, $ok, $a.Substring(0, 12)
}
"mod-off: $($Routes.Count - $bad)/$($Routes.Count) identical"

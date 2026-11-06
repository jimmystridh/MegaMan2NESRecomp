# All three mods on (widescreen + slide + charge): native vs --interp-only hashes on the backports routes of every stage
# and Wily, in both widescreen spawn modes; then the widescreen census (stock vs combined).
param([string[]]$Kinds = @('slide','charge'), [string]$Exe = 'F:\Projects\nesrecomp\_wt-mm2-backports\build_int\MegaMan2Recomp.exe',
      [string]$Mm4 = 'F:\Projects\nesrecomp\_donor\Mega Man 4 (USA).nes', [string]$Out = 'qa\comb')
$py = 'C:\Users\Matthew\AppData\Local\Programs\Python\Python312\python.exe'
$env:SDL_VIDEODRIVER = 'dummy'
$all = @('heat','air','wood','bubble','quick','flash','metal','crash','wily_1','wily_2','wily_3','wily_4','wily_5','wily_6')
$routes = @(); foreach ($k in $Kinds) { foreach ($a in $all) { $routes += "tests/routes/bp/${k}_$a.route" } }
$feat = @("--extra=--mm4-rom", "--extra=$Mm4", "--extra=--slide", "--extra=on", "--extra=--charge", "--extra=on")
foreach ($mode in '32:9','32:9,classic') {
    & $py tools/ws_route.py "$Out\native" $mode @routes --exe $Exe --shot-every 100000 --jobs 4 @feat | Out-Null
    & $py tools/ws_route.py "$Out\interp" $mode @routes --exe $Exe --shot-every 100000 --jobs 4 @feat --extra=--interp-only | Out-Null
}
$bad = 0; $n = 0
foreach ($mode in '32-9','32-9_classic') {
    foreach ($r in Get-ChildItem "$Out\native\$mode" -Directory) {
        $a = "$Out\native\$mode\$($r.Name)\hash"; $b = "$Out\interp\$mode\$($r.Name)\hash"
        $n++
        if (-not (Test-Path $b) -or (Get-FileHash $a).Hash -ne (Get-FileHash $b).Hash) { $bad++; "{0} {1} DIFFERENT" -f $mode, $r.Name | Add-Content "$Out\summary.txt" }
    }
}
"parity: $($n - $bad)/$n identical native vs interp" | Add-Content "$Out\summary.txt"
'done' | Add-Content "$Out\summary.txt"

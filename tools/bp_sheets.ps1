# Contact sheets (evidence) for every stage: slide and charge, opening area and boss room.
param([string[]]$Stages = @('heat','air','wood','bubble','quick','flash','metal','crash'),
      [string]$Exe = 'build\MegaMan2Recomp.exe', [string]$Mm4 = 'F:\Projects\nesrecomp\_donor\Mega Man 4 (USA).nes')
$py = 'C:\Users\Matthew\AppData\Local\Programs\Python\Python312\python.exe'
foreach ($s in $Stages) {
    foreach ($f in @('slide','charge')) {
        $dir = "qa\bp\${f}_$s"
        foreach ($seg in @('start','boss')) {
            $state = if ($seg -eq 'start') { "$dir\${s}_start.cycstate" } else { "$dir\${s}_boss_door.cycstate" }
            if (-not (Test-Path $state)) { "missing $state"; continue }
            $step = if ($f -eq 'slide') { 4 } else { 6 }
            & $py tools/bp_shots.py --exe (Resolve-Path $Exe).Path --state $state --segment "tests/routes/bp/${f}_$seg.route" --mm4 $Mm4 `
                --out "qa\bp\sheets\${f}_${s}_$seg" --pick $f --step $step --max 24 2>&1 | Select-Object -Last 1
        }
    }
}

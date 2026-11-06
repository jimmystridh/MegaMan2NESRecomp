# Run every generated backports route with both features on, native vs --interp-only parity.
param([string[]]$Kinds = @('slide','charge'), [string[]]$Stages = @('heat','air','wood','bubble','quick','flash','metal','crash'), [string]$Exe = 'build\MegaMan2Recomp.exe',
      [string]$Summary = 'qa\bp\suite.txt')
New-Item -ItemType Directory -Force (Split-Path $Summary) | Out-Null
Remove-Item $Summary -ErrorAction SilentlyContinue
foreach ($s in $Stages) {
    foreach ($f in $Kinds) {
        $out = "qa\bp\${f}_$s"
        $j = & .\tools\bp_qa.ps1 -Route "tests/routes/bp/${f}_$s.route" -Features slide,charge -Exe $Exe -Out $out 2>&1 | Select-Object -Last 1
        "${f}_$s $j" | Add-Content $Summary
    }
}
"done" | Add-Content $Summary

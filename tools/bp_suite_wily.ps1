# The Wily routes with the backports on (generic opening play replaced), native vs --interp-only parity.
param([string[]]$Kinds = @('slide','charge'), [string[]]$Wily = @('1','2','3','4','5','6'), [string]$Exe = 'build\MegaMan2Recomp.exe', [string]$Summary = 'qa\bp\suite_wily.txt')
New-Item -ItemType Directory -Force (Split-Path $Summary) | Out-Null
Remove-Item $Summary -ErrorAction SilentlyContinue
foreach ($w in $Wily) {
    foreach ($f in $Kinds) {
        $j = & .\tools\bp_qa.ps1 -Route "tests/routes/bp/${f}_wily_$w.route" -Features slide,charge -Exe $Exe -Out "qa\bp\${f}_wily_$w" 2>&1 | Select-Object -Last 1
        "${f}_wily_$w $j" | Add-Content $Summary
    }
}
"done" | Add-Content $Summary

# Backports alone on the integrated build: each route's hashes must equal the feat/backports build's (qa_ref_bp).
param([string[]]$Names, [string]$Exe = 'build_int\MegaMan2Recomp.exe', [string]$Summary = 'qa\int_bp_alone.txt')
foreach ($n in $Names) {
    & .\tools\bp_qa.ps1 -Route "tests/routes/bp/$n.route" -Features slide,charge -Exe $Exe -Out "qa\int\$n" -NoInterp | Out-Null
    $a = (Get-FileHash "qa_ref_bp\$n.hash").Hash; $b = (Get-FileHash "qa\int\$n\native.hash").Hash
    $ok = if ($a -eq $b) { 'IDENTICAL' } else { 'DIFFERENT' }
    "{0,-18} {1}" -f $n, $ok | Add-Content $Summary
}
'done' | Add-Content $Summary

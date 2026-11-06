# The corrected backports branch (worktree _wt-mm2-bpref) vs the integrated build, backports alone, on the slide routes.
param([string[]]$Names, [string]$Exe = 'F:\Projects\nesrecomp\_wt-mm2-bpref\build\MegaMan2Recomp.exe', [string]$Summary = 'qa\int_bpref.txt')
foreach ($n in $Names) {
    & .\tools\bp_qa.ps1 -Route "tests/routes/bp/$n.route" -Features slide,charge -Exe $Exe -Out "qa\bpref\$n" -NoInterp | Out-Null
    $a = (Get-FileHash "qa\bpref\$n\native.hash").Hash; $b = (Get-FileHash "qa\int\$n\native.hash").Hash
    $ok = if ($a -eq $b) { 'IDENTICAL' } else { 'DIFFERENT' }
    "{0,-18} {1}" -f $n, $ok | Add-Content $Summary
}
'done' | Add-Content $Summary

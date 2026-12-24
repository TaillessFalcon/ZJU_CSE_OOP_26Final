$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
$folder = Join-Path $PSScriptRoot '..'
$scratch = Join-Path ([IO.Path]::GetTempPath()) ('计算图 测试 ' + [guid]::NewGuid())
New-Item -ItemType Directory -Path $scratch | Out-Null
Copy-Item -LiteralPath "$folder/Scheduler.exe" -Destination $scratch
Copy-Item -LiteralPath "$folder/examples" -Destination $scratch -Recurse
function Assert-Result($condition, $name) {
    if (!$condition) { throw "Failed $name" }
    Write-Output "PASS $name"
}
function Invoke-GraphCheck([string]$data,[string]$devices='A:2:8,B:1:3') {
    $path = "$scratch/样例 输入.txt"
    [IO.File]::WriteAllText($path,$data,[Text.UTF8Encoding]::new($true))
    & "$scratch/Scheduler.exe" --devices $devices $path | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'Graph failed' }
    return Read-Experiment
}
function Read-Experiment {
    $raw = [IO.File]::ReadAllText("$scratch/output/report.html",[Text.Encoding]::UTF8)
    return ($raw.Split('id="data">',[StringSplitOptions]::None)[1].Split('</script>',[StringSplitOptions]::None)[0] | ConvertFrom-Json)
}
& "$scratch/Scheduler.exe" --no-open | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'Default demo failed' }
$result = Read-Experiment
Assert-Result (($result.stages.nodes.Count -eq 22) -and (($result.stages | ForEach-Object { $_.nodes.Count }) -join ',') -eq '7,6,5,4') 'stages'
$original = @($result.runs | Where-Object { $_.policy -in @('最低负载','EFT','QUBO') })
Assert-Result (($original.ms -join ',') -eq '11,11,11,10,9,8.5,8.5,8.5,8.5,11.5,7.5,10.5') '12 original schedules'
$extra = @($result.runs | Where-Object { $_.policy -eq 'QUBO 复选' })
Assert-Result (($extra.ms -join ',') -eq '8.5,7.5') 'two replay selections'
$demoQ = $result.runs[11]
Assert-Result (($demoQ.shortlist.latency -join ',') -eq '10.5,7.5,10,8.5' -and $demoQ.winner -eq 1) 'four distinct candidates and winner'
Assert-Result ($result.runs[5].winner -eq 0) 'keep original on no improvement'
function Get-LatencyRun($record) {
    return $record.runs | Where-Object { $_.policy -eq '时延退火' -and $_.stage -eq $record.stages[-1].id }
}
$direct = Get-LatencyRun $result
Assert-Result ($direct.ms -eq 7.5 -and $direct.score -eq $direct.ms -and $direct.ms -eq $demoQ.fastest) 'latency is the score'
Assert-Result ($direct.steps -eq 6000 -and $direct.seed -eq $demoQ.seed -and $direct.startTemperature -eq $demoQ.startTemperature -and $direct.endTemperature -eq $demoQ.endTemperature) 'same search settings'
Assert-Result ($direct.trace[0][1] -eq 8.5 -and $direct.trace[-1][1] -eq $direct.ms -and $direct.overCapacity -gt 0) 'initial and best latency, over-capacity handled'
Assert-Result (($result.runs | Where-Object { $_.policy -eq '时延退火' }).Count -eq 2) 'two direct searches'
Assert-Result ($result.stages[3].values[0] -eq 30) 'out=30'
Assert-Result ($result.variants.Count -eq 8 -and @($result.variants | Where-Object { $_.values[0] -ne 30 }).Count -eq 0) 'all cost variants preserve output'
$loads = @($result.trials | Where-Object { $_.policy -eq '最低负载' -and $_.stage -in @(0,1,3,7) })
Assert-Result (($loads.ms -join ',') -eq '10,8.5,12,11.5' -and $result.trials[$result.winner].ms -eq 7.5) 'cost-aware selection and CSE regression'
$archive = Get-ChildItem -LiteralPath "$scratch/output" -Directory -Filter 'run-*' | Select-Object -First 1
$json = [IO.File]::ReadAllText((Join-Path $archive.FullName 'result.json'))
Assert-Result (([IO.File]::ReadAllText("$scratch/output/report.html")).Contains($json)) 'archive matches rendered data'
Assert-Result ($result.runs[5].feasible -eq 64 -and $result.runs[11].feasible -eq 15) 'capacity enumeration'
Assert-Result ($result.runs[3].used[1] -eq 3 -and $result.runs[9].traffic -eq 1) 'memory and transfers'
foreach ($r in $result.runs) {
    $last = [double[]]::new($r.devices.Count)
    $g = $result.stages[$r.stage]
    $indices = if ($r.tasks.Count) { 0..($r.tasks.Count-1) | Sort-Object { $r.tasks[$_][1] } }
    foreach ($i in $indices) {
        $d,$a,$b = $r.tasks[$i]
        if ($a -lt $last[$d]) { throw 'overlap' }
        foreach ($parent in $g.nodes[$i].parents) {
            $prev = $r.tasks[$parent]
            $delay = if ($prev[0] -eq $d) {0} else {$g.nodes[$parent].mb / $result.bandwidth}
            if ($a -lt $prev[2]+$delay) { throw 'dependency' }
        }
        $last[$d] = $b
    }
    if (($last | Measure-Object -Maximum).Maximum -ne $r.ms) { throw 'latency' }
    if ($r.policy -eq 'QUBO' -and [math]::Abs($r.optimal-$r.score) -gt 0.000001) { throw 'score' }
}
Write-Output 'PASS timeline and energy'
$gapText = [IO.File]::ReadAllText("$scratch/examples/heft-gap.txt")
$gap = Invoke-GraphCheck $gapText
$h = $gap.runs | Where-Object { $_.policy -eq 'HEFT' -and $_.stage -eq 3 }
Assert-Result ($h.ms -eq 8 -and $gap.runs[10].ms -eq 10 -and $gap.runs[11].fastest -gt $h.ms) 'HEFT can beat fixed-order enumeration'
Assert-Result (($h.order -join ',') -eq '0,2,1,4,3' -and ($h.rank -join ',') -eq '13,5,9.5,1.5,1.875') 'upward ranks and priority order'
Assert-Result (($h.tasks[4] -join ',') -eq '1,0,2.5' -and $h.tasks[1][1] -eq 2.5) 'insert into exact gap'
$swap = Invoke-GraphCheck ($gapText -replace '(OP short [^\r\n]+)\r?\n(OP long [^\r\n]+)',"`$2`n`$1")
$other = $swap.runs | Where-Object { $_.policy -eq 'HEFT' -and $_.stage -eq 3 }
Assert-Result ($other.ms -eq $h.ms -and $swap.runs[10].ms -ne $gap.runs[10].ms) 'declaration order sensitivity'
$cse = Invoke-GraphCheck ([IO.File]::ReadAllText("$scratch/examples/cse-cost.txt"))
$best = $cse.trials[$cse.winner]
$allOn = @($cse.trials | Where-Object { $_.stage -eq 7 } | ForEach-Object { $_.ms })
Assert-Result ($best.stage -eq 0 -and $best.ms -eq 8 -and ($allOn | Measure-Object -Minimum).Minimum -eq 10) 'retain duplicated computation when sharing costs more'
& "$scratch/Scheduler.exe" --hardware "$scratch/examples/heterogeneous.cfg" "$scratch/examples/demo.txt" | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'hardware mode' }
$hardware = Read-Experiment
Assert-Result ($hardware.contention -and $hardware.links[0][1] -eq 1 -and $hardware.links[1][0] -eq 1.5 -and $hardware.runs[11].error -and $hardware.runs[-1].memory.Count -eq 3) 'hardware report and disabled static models'
$miss=Invoke-GraphCheck ([IO.File]::ReadAllText("$scratch/examples/rerank-miss.txt"))
$missTop=$miss.runs | Where-Object { $_.policy -eq 'QUBO 复选' -and $_.stage -eq $miss.stages[-1].id }
Assert-Result ($missTop.ms -eq 7.5 -and (Get-LatencyRun $miss).ms -eq 6.5 -and $miss.runs[11].fastest -eq 6.5) 'replay misses the fastest allocation when it is outside the shortlist'
$demo = [IO.File]::ReadAllText("$scratch/examples/demo.txt")
Assert-Result ((Invoke-GraphCheck ($demo.Replace('INPUT V 2','INPUT V -6'))).stages[3].values[0] -eq 0) 'ReLU'
Assert-Result ((Invoke-GraphCheck ($demo.Replace('INPUT X 2','INPUT X 3'))).stages[3].values[0] -eq 36) 'runtime input'
$complex = Invoke-GraphCheck ([IO.File]::ReadAllText("$scratch/examples/complex.txt"))
Assert-Result ($complex.stages[0].changes[0] -eq 'unused' -and ($complex.stages[3].values -join ',') -eq '1,-1') 'forward and unused'
$one = "INPUT X 3`nOP y MUL X X 2 1000 4 1`nOUTPUT y"
$same = Invoke-GraphCheck $one
Assert-Result ($same.runs[6].ms -eq $same.runs[9].ms) 'equal'
$fixed = Invoke-GraphCheck ($one.Replace('INPUT','CONST'))
Assert-Result ($fixed.runs[11].ms -eq 0 -and $fixed.stages[3].values[0] -eq 9) 'constant only'
Assert-Result ($fixed.runs[11].shortlist.Count -eq 0) 'no selection on empty graph'
Assert-Result ((Get-LatencyRun $fixed).ms -eq 0 -and (Get-LatencyRun $fixed).steps -eq 0) 'no search on empty graph'
$fast = Invoke-GraphCheck "INPUT X 3`nOP a MUL X X 10 1000 4 1`nOP b ADD X X 2 1000 4 1`nOUTPUT a`nOUTPUT b"
Assert-Result ($fast.runs[9].ms -lt $fast.runs[6].ms) 'speedup'
$over = Invoke-GraphCheck ($one.Replace('4 1','4 9'))
Assert-Result ($over.runs[11].error -and !$over.runs[11].feasible) 'infeasible'
Assert-Result ($over.runs[11].shortlist.Count -eq 0) 'no selection when infeasible'
Assert-Result ((Get-LatencyRun $over).error -and !(Get-LatencyRun $over).tasks.Count) 'no illegal replay'
$recover = Invoke-GraphCheck ($one.Replace('4 1','4 2')) 'A:2:1,B:1:2'
Assert-Result ((Get-LatencyRun $recover).tasks[0][0] -eq 1 -and (Get-LatencyRun $recover).trace[0][0] -gt 0) 'infeasible start can recover'
$impossible = Invoke-GraphCheck ($one.Replace('4 1','4 4')) 'A:2:1,B:1:2'
Assert-Result ((Get-LatencyRun $impossible).error -and (Get-LatencyRun $impossible).steps -eq 0) 'insufficient total memory'
$onlyA = Invoke-GraphCheck ($one.Replace('4 1','4 4'))
Assert-Result ($onlyA.runs[11].shortlist.Count -eq 1 -and $onlyA.runs[11].winner -eq 0) 'only one feasible allocation'
$extra = Invoke-GraphCheck ($demo+"`nOUTPUT total")
Assert-Result ($extra.stages[3].nodes.Count -eq 5) 'fusion guard'
foreach ($bad in @($one.Replace('X X','Z X'),$one.Replace('X X','y X'),$one.Replace('X X','X'),$one.Replace('OUTPUT y','OUTPUT z'),($one+"`nINPUT X 5"),$one.Replace('4 1','4 -1'))) {
    [IO.File]::WriteAllText("$scratch/bad.txt",$bad)
    & "$scratch/Scheduler.exe" "$scratch/bad.txt" 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 1) { throw "invalid input accepted $bad" }
}
Write-Output 'PASS 6 rejected inputs'
$reverse = @'
INPUT X 2
INPUT Y 3
OP early ADD X Y 2 250000 4 1
OP use MUL early early 3 250000 4 1
OP named ADD Y X 2 250000 4 1
OUTPUT named
OUTPUT use
'@
$merged = (Invoke-GraphCheck $reverse).stages[-1]
Assert-Result (($merged.nodes.name -join ',') -eq 'named,use' -and ($merged.nodes[1].inputs -join ',') -eq 'named,named' -and ($merged.values -join ',') -eq '5,25') 'CSE reverse rewrite'
$both = (Invoke-GraphCheck ($reverse+"`nOUTPUT early")).stages[-1]
Assert-Result ($both.nodes.Count -eq 2 -and ($both.outputs -join ',') -eq 'named,use,early' -and ($both.values -join ',') -eq '5,25,5') 'two public output names'
foreach ($argsText in @('2.0000001 250000 4 1','2 250000 4 2','2 125000 4 1')) {
    $variant = $reverse.Replace('Y X 2 250000 4 1',"Y X $argsText")
    Assert-Result ((Invoke-GraphCheck $variant).stages[-1].nodes.Count -eq 3) "CSE distinguishes $argsText"
}
function Get-QuboRun($record,$count) {
    return $record.runs | Where-Object { $_.policy -eq 'QUBO' -and $_.stage -eq $record.stages[-1].id -and $_.devices.Count -eq $count }
}
$three = 'Core:1:2,Aux:1:3,Fast:4:5'
$trial = Invoke-GraphCheck $one $three
$third = Get-QuboRun $trial 3
Assert-Result ($third.count -eq 3 -and $third.feasible -eq 3 -and $third.tasks[0][0] -eq 2 -and $third.devices[2].speed -eq 4 -and $third.devices[2].capacity -eq 5) 'third device is fastest'
Assert-Result ((Get-LatencyRun $trial).tasks[0][0] -eq 2) 'latency search on three devices'
$scaled = Get-QuboRun (Invoke-GraphCheck ($one.Replace('2 1000','2000 1000')) $three) 3
Assert-Result ($scaled.startTemperature -eq 1000*$third.startTemperature -and $scaled.endTemperature -eq 1000*$third.endTemperature -and $scaled.tasks[0][0] -eq 2) 'adaptive temperatures'
$large = Get-QuboRun (Invoke-GraphCheck ($one.Replace('2 1000 4 1','2.7 1000 4 500000')) 'X:3:1000000,Y:1:999999') 2
Assert-Result ([Math]::Abs($large.score-0.9) -lt 1e-9 -and $large.feasible -eq 2) 'large capacity precision'
$threeRuns = Invoke-GraphCheck $demo 'Core:2:8,Aux:1:3,Fast:4:5'
$threeQ = Get-QuboRun $threeRuns 3
Assert-Result ($threeQ.count -eq 81 -and $threeQ.feasible -eq 80 -and [Math]::Abs($threeQ.score-$threeQ.optimal) -lt 0.000001) '3^4 enumeration'
$many = Get-QuboRun (Invoke-GraphCheck $demo 'A:2:8,B:1:3,C:4:5,D:3:4,E:2:8') 5
Assert-Result ($many.count -eq 625 -and $many.feasible -eq 624) '5^4 enumeration'
$single = Invoke-GraphCheck $one 'Solo:3:1'
Assert-Result ($single.runs.Count -eq 6 -and (Get-QuboRun $single 1).steps -eq 0) 'single device'
foreach ($badSpec in @('A:2:8,A:1:3','A:0:1','A:1:0','A:1:2,','X<:1:2')) {
    & "$scratch/Scheduler.exe" --devices $badSpec 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 1) { throw "invalid device accepted $badSpec" }
}
Write-Output 'PASS invalid device declarations'
$chain = @("INPUT x0 1")
for ($i=1; $i -le 17; $i++) {
    $chain += "OP x$i RELU x$($i-1) 2 250000 4 1"
}
$chain += "OUTPUT x17"
$longGraph = Invoke-GraphCheck ($chain -join "`n") 'A:2:17,B:1:17'
Assert-Result ((Get-QuboRun $longGraph 2).count -eq 0 -and (Get-LatencyRun $longGraph).ms -eq 17) 'direct search without enumeration'
$devices = (1..100 | ForEach-Object { "D${_}:1:17" }) -join ','
$noMatrix = Invoke-GraphCheck ($chain -join "`n") $devices
Assert-Result ((Get-QuboRun $noMatrix 100).error -and (Get-LatencyRun $noMatrix).ms -eq 34) 'direct search without Q matrix'
Write-Output $scratch

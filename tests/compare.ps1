param([string]$Compiler = 'g++')
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath (Join-Path $PSScriptRoot '..')
$exe = 'compare-' + [guid]::NewGuid() + '.exe'
try {
    New-Item -ItemType Directory -Path 'output' -Force | Out-Null
    $sources = @('tests/compare.cpp','src/Graph.cpp','src/Optimizer.cpp','src/Simulator.cpp',
                 'src/Scheduler.cpp','src/Annealing.cpp','src/LatencyScheduler.cpp','src/Qubo.cpp','src/Rerank.cpp')
    & $Compiler -std=c++11 -O2 -Wall -Wextra -static -finput-charset=UTF-8 -fexec-charset=UTF-8 @sources -o $exe
    if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
    & (Join-Path (Get-Location) $exe)
    if ($LASTEXITCODE -ne 0) { throw 'Comparison failed' }
    $run = Join-Path 'output/comparisons' ([DateTime]::UtcNow.ToString("yyyyMMddTHHmmssfffffffZ"))
    New-Item -ItemType Directory -Path $run | Out-Null
    Copy-Item -LiteralPath 'output/annealing-125.csv','output/annealing-scale.csv','examples/demo.txt' -Destination $run
    Write-Output "Archive $run"
    Import-Csv -LiteralPath 'output/annealing-scale.csv' | Format-Table -AutoSize
} finally {
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe }
    Pop-Location
}

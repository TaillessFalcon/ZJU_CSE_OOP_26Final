param([string]$Compiler = 'g++')
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
    $sources = Get-ChildItem -LiteralPath 'src' -Filter '*.cpp' | ForEach-Object { 'src/' + $_.Name }
    & $Compiler -std=c++11 -O2 -Wall -Wextra -static -municode -finput-charset=UTF-8 -fexec-charset=UTF-8 @sources -o Scheduler.exe -lshell32
    if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
} finally { Pop-Location }

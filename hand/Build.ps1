param([string]$Compiler = 'g++.exe')
$ErrorActionPreference = 'Stop'
$compilerCommand = Get-Command $Compiler -ErrorAction SilentlyContinue
if(-not $compilerCommand){throw 'MinGW-w64 g++ not found. Pass -Compiler with its full path.'}
$Compiler = $compilerCommand.Source
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
    & $compiler -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -shared -static -static-libgcc -static-libstdc++ '-Wl,--exclude-all-symbols' driver_proxy.cpp -o driver_pico.dll
    if ($LASTEXITCODE -ne 0) { throw 'Driver build failed.' }
    & $compiler -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -static -static-libgcc -static-libstdc++ -municode tests.cpp -o gesture-tests.exe
    if ($LASTEXITCODE -ne 0) { throw 'Test build failed.' }
    & .\gesture-tests.exe
    if ($LASTEXITCODE -ne 0) { throw 'Tests failed.' }
} finally { Pop-Location }

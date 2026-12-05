param([string]$Compiler = 'g++.exe')
$ErrorActionPreference = 'Stop'
$compilerCommand = Get-Command $Compiler -ErrorAction SilentlyContinue
if(-not $compilerCommand){throw 'MinGW-w64 g++ not found. Pass -Compiler with its full path.'}
$Compiler = $compilerCommand.Source
$ErrorActionPreference='Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
    & $compiler -std=c++17 -O2 -Wall -Wextra -Wno-misleading-indentation -shared -static -static-libgcc -static-libstdc++ '-Wl,--exclude-all-symbols' desktop_proxy.cpp exports.def -lbcrypt -lshell32 -o ps_pico_connect_external_sdk.dll
    if($LASTEXITCODE -ne 0){throw 'SDK proxy build failed'}
    foreach($source in @('tests')){
        & $compiler -std=c++17 -O2 -Wall -Wextra -Wno-misleading-indentation -static ($source+'.cpp') -o ($source+'.exe')
        if($LASTEXITCODE -ne 0){throw 'Protocol test build failed'}
        & (Join-Path $PSScriptRoot ($source+'.exe'))
        if($LASTEXITCODE -ne 0){throw 'Protocol tests failed'}
    }
} finally {Pop-Location}

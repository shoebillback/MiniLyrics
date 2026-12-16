param(
 [switch]$CI,
 [switch]$Offline
)
$ErrorActionPreference='Stop'
$testsRoot=$PSScriptRoot
$repoRoot=Split-Path $testsRoot -Parent

Write-Output '=== JS unit and integration tests ==='
$jsTests=Get-ChildItem -Path $testsRoot -Filter '*.test.cjs' | Sort-Object Name | ForEach-Object { $_.FullName }
& node --test $jsTests
if($LASTEXITCODE -ne 0){throw 'Node.js test suite failed'}

Write-Output '=== Standalone C++ unit tests ==='
$unitDir=Join-Path $repoRoot 'work/unit-tests'
New-Item -ItemType Directory -Force -Path $unitDir | Out-Null
$exe=Join-Path $unitDir 'unit.test.exe'
& g++ -std=c++17 -Os -Wall -Wextra -Wno-misleading-indentation -DUNICODE -D_UNICODE (Join-Path $testsRoot 'unit.test.cpp') -o $exe -luser32 -lgdi32
if($LASTEXITCODE -ne 0){throw 'Compilation failed for unit.test.cpp'}
& $exe
if($LASTEXITCODE -ne 0){throw 'Test failed for unit.test.cpp'}

Write-Output '=== Native host regression suites ==='
$focus=if($Offline){'offline'}elseif($CI){'ci'}else{'all'}
& (Join-Path $testsRoot 'native.ps1') -Focus $focus

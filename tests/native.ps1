param([string]$ResultDirectory = (Join-Path (Get-Location) 'work/native-host-regression'), [ValidateSet('all','ci','offline')][string]$Focus='all')
$ErrorActionPreference='Stop'
New-Item -ItemType Directory -Force -Path $ResultDirectory | Out-Null
$resultPath = (Resolve-Path -LiteralPath $ResultDirectory).Path
$testExecutable = Join-Path $resultPath 'native-host.test.exe'
$nativeArgs = @('-std=c++17','-Os','-static','-DUNICODE','-D_UNICODE',(Join-Path $PSScriptRoot 'native-host.test.cpp'),'-o',$testExecutable,
 '-ld3d11','-ld3dcompiler','-ldxgi','-ld2d1','-ldwrite','-lwindowscodecs','-lwinhttp','-lws2_32','-lbcrypt','-lcrypt32','-lole32','-luuid','-lshell32','-lgdi32')
& g++ @nativeArgs
if($LASTEXITCODE -ne 0){throw 'Native regression compilation failed'}
$previousSettings = $env:MINILYRICS_SETTINGS
try {
 $env:MINILYRICS_SETTINGS = Join-Path $resultPath 'unused-settings.json'
 & node (Join-Path $PSScriptRoot 'session-replay.cjs') $testExecutable $resultPath
 if($LASTEXITCODE -ne 0){throw 'Session replay failed'}
 & $testExecutable $resultPath $Focus
 if($LASTEXITCODE -ne 0){throw 'Native regression failed'}
} finally { $env:MINILYRICS_SETTINGS = $previousSettings }

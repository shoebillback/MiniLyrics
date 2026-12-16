param([ValidateRange(1,86400)][int]$Seconds=120,[string]$Label="soak",[switch]$Accelerated,[ValidateSet(-1,0,4,5,6,7)][int]$FixedMode=-1)
$ErrorActionPreference="Stop"
if($Label -notmatch '^[a-zA-Z0-9_-]+$'){throw 'Bad label'}
$dir=Join-Path (Split-Path $PSScriptRoot) 'work'
New-Item -ItemType Directory -Force $dir | Out-Null
$bin=Join-Path $dir "$Label.exe"
& g++ -std=c++17 -Os -static -DUNICODE -D_UNICODE (Join-Path $PSScriptRoot 'soak.cpp') -o $bin -ld3d11 -ld3dcompiler -ldxgi -ld2d1 -ldwrite -lwindowscodecs -lwinhttp -lws2_32 -lbcrypt -lcrypt32 -lole32 -luuid -lshell32 -lgdi32 -lpsapi -lpowrprof
if($LASTEXITCODE){throw "Build failed"}
$old=$env:MINILYRICS_SETTINGS
try{
 $env:MINILYRICS_SETTINGS=Join-Path $dir "$Label-$PID.json"
 $mode=if($Accelerated){'fast'}else{'realtime'}
 & $bin $Seconds $mode $FixedMode | Tee-Object -FilePath (Join-Path $dir "$Label.csv")
 if($LASTEXITCODE){throw "Run failed"}
}finally{$env:MINILYRICS_SETTINGS=$old}

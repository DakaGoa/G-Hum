# Builds one target: GHum_VST3, GHum_Standalone or GHumTests. Memory is the limit, not cores: each JUCE file needs over 1 GB to compile.
param([string]$Target = "GHum_VST3", [int]$Jobs = 2)
if (-not (Test-Path "$PSScriptRoot\build\CMakeCache.txt")) { cmake -S $PSScriptRoot -B "$PSScriptRoot\build" -A x64 }
cmake --build "$PSScriptRoot\build" --config Release --target $Target -- "-m:1" "-p:CL_MPCount=$Jobs" "-v:m" -nologo
exit $LASTEXITCODE

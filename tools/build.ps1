param(
    [string]$IdfPath = $env:IDF_PATH,
    [ValidateSet('esp32c3', 'esp32s3')]
    [string]$Target = 'esp32c3',
    [string]$BuildDir = ''
)
$ErrorActionPreference = 'Stop'
$env:PYTHONUTF8 = '1'
$env:PYTHONIOENCODING = 'utf-8'
if (-not $IdfPath) { throw 'Set IDF_PATH to your ESP-IDF v5.5.x installation.' }
if (-not $BuildDir) { $BuildDir = if ($Target -eq 'esp32c3') { 'build_c3' } else { 'build' } }
$projectRoot = Split-Path -Parent $PSScriptRoot
Push-Location $projectRoot
try {
    . (Join-Path $IdfPath 'export.ps1')
    python (Join-Path $IdfPath 'tools/idf.py') -B $BuildDir "-DIDF_TARGET=$Target" "-DSDKCONFIG=$BuildDir/sdkconfig" build
    if ($LASTEXITCODE -ne 0) { throw 'ESP-IDF build failed' }
    python tools/check_elf.py "$BuildDir/Godox-S3-Trigger.elf" --waves components/godox_waveform/waves
    if ($LASTEXITCODE -ne 0) { throw 'RF memory validation failed' }
} finally { Pop-Location }

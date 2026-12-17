<#
.SYNOPSIS
    Compile the clockless tablebase generator and build/verify the tables.
.EXAMPLE
    powershell -File tools\tb_clockless\build.ps1 -OutDir D:\ThaiMakhosEngine\build\tb_clockless -MaxPieces 5
    powershell -File tools\tb_clockless\build.ps1 -OutDir D:\ThaiMakhosEngine\build\tb_clockless -MaxPieces 6 -Verify
#>
param(
    [string]$OutDir,
    [ValidateRange(2, 6)][int]$MaxPieces = 5,
    [ValidateRange(1, 64)][int]$Threads = 8,
    [switch]$CompileOnly,
    [switch]$Verify
)

$ErrorActionPreference = 'Stop'
$ProjectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if (-not $OutDir) { $OutDir = Join-Path $ProjectRoot 'build\tb_clockless' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$Clang = 'C:\Program Files\LLVM\bin\clang.exe'
if (-not (Test-Path -LiteralPath $Clang)) { throw 'LLVM clang is required' }
$Source = Join-Path $ProjectRoot 'native\makhos_tb_clockless.c'
$Exe = Join-Path $OutDir 'makhos_tb_clockless.exe'

& $Clang -O3 -march=native -std=c17 -Wall -Wextra -Werror -Wno-unused-function -fopenmp $Source -o $Exe
if ($LASTEXITCODE -ne 0) { throw "compile failed ($LASTEXITCODE)" }
Write-Output "Built $Exe"
if ($CompileOnly) { return }

# The generator lowers its own priority to below normal.
& $Exe build $OutDir $MaxPieces $Threads 2>&1 | Tee-Object -FilePath (Join-Path $OutDir "build$MaxPieces.log") -Append
if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
if ($Verify) {
    & $Exe verify $OutDir 2 $MaxPieces $Threads 2>&1 | Tee-Object -FilePath (Join-Path $OutDir "verify2-$MaxPieces.log")
    if ($LASTEXITCODE -ne 0) { throw "verify failed ($LASTEXITCODE)" }
}

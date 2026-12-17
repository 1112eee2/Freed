<#
.SYNOPSIS
    Shared build orchestrator and variant configuration for ThaiMakhosEngine.
.DESCRIPTION
    Consolidates build logic, compiler detection, prerequisite verification,
    A/B reproducible compilation, and manifest generation across all engine variants.
#>
param(
    [Parameter(Mandatory=$true, Position=0)]
    [ValidateSet('native', 'nnue_scalar', 'nnue_incremental', 'nnue_avx2', 'nnue_avx2_update', 'nnue_search_candidate', 'endgame_c1', 'endgame_c2', 'endgame_c3', 'endgame_c4', 'cpuid')]
    [string]$Variant,

    [Parameter(Mandatory=$false, Position=1)]
    [string]$OutputDirectory,

    [Parameter(Mandatory=$false)]
    [switch]$VerifyOnly,

    [Parameter(Mandatory=$false)]
    [switch]$StrictSearchKey,

    [Parameter(Mandatory=$false)]
    [switch]$TablebaseDrawCutoff,

    [Parameter(Mandatory=$false)]
    [switch]$TablebaseWdl,

    # The invincible2 profile's clockless WDL + distance tables (native/makhos_tbc_probe.c).
    [Parameter(Mandatory=$false)]
    [switch]$TablebaseClockless,

    [Parameter(Mandatory=$false)]
    [switch]$ReverseFutility,

    [Parameter(Mandatory=$false)]
    [switch]$NullEvalGuard,

    [Parameter(Mandatory=$false)]
    [switch]$LogLmr,

    [Parameter(Mandatory=$false)]
    [switch]$HistoryMalus,

    [Parameter(Mandatory=$false)]
    [switch]$Singular,

    [Parameter(Mandatory=$false)]
    [switch]$NullVerify,

    [Parameter(Mandatory=$false)]
    [switch]$TtClocklessKey,

    [Parameter(Mandatory=$false)]
    [switch]$TtCluster16,

    [Parameter(Mandatory=$false)]
    [switch]$NnueFastAvx2,

    [Parameter(Mandatory=$false)]
    [switch]$NnueU2,

    [Parameter(Mandatory=$false)]
    [switch]$NnueU3,

    [Parameter(Mandatory=$false)]
    [int]$NnueBuckets = 0,

    [Parameter(Mandatory=$false)]
    [switch]$LazySmp,

    [Parameter(Mandatory=$false)]
    [switch]$Tunable,

    [Parameter(Mandatory=$false)]
    [switch]$SmartTime,

    [Parameter(Mandatory=$false)]
    [switch]$SmartTimeV2,

    [Parameter(Mandatory=$false)]
    [switch]$QsearchFast,

    [Parameter(Mandatory=$false)]
    [switch]$NmpZugVerify,

    [Parameter(Mandatory=$false)]
    [switch]$SmpFrontierVote,

    [Parameter(Mandatory=$false)]
    [switch]$SmpNmpTaintVerify,

    [Parameter(Mandatory=$false)]
    [switch]$CorrHist,

    [Parameter(Mandatory=$false)]
    [switch]$CorrHistRaw,

    [Parameter(Mandatory=$false)]
    [switch]$ContHist,

    [Parameter(Mandatory=$false)]
    [switch]$HistDecay,

    [Parameter(Mandatory=$false)]
    [switch]$AdaptiveNmp,

    [Parameter(Mandatory=$false)]
    [switch]$CutNodeLmr,

    [Parameter(Mandatory=$false)]
    [switch]$HistLmr,

    [Parameter(Mandatory=$false)]
    [int]$HistLmrDiv = 0,

    [Parameter(Mandatory=$false)]
    [int]$HistLmrMax = 0,

    [Parameter(Mandatory=$false)]
    [int]$HistLmrBias = 0,

    [Parameter(Mandatory=$false)]
    [switch]$SpeedPackV2,

    [Parameter(Mandatory=$false)]
    [switch]$SpeedPackV3,

    [Parameter(Mandatory=$false)]
    [switch]$SpeedPackV3B,

    [Parameter(Mandatory=$false)]
    [switch]$PersistentSmpPool,

    [Parameter(Mandatory=$false)]
    [ValidateSet('baseline', 'x86-64', 'sse41-popcnt', 'avx2', 'bmi2', 'avxvnni', 'avx512vnni', 'znver3', 'cpuid')]
    [string]$IsaTier = 'baseline',

    [Parameter(Mandatory=$false)]
    [switch]$PgoGenerate,

    [Parameter(Mandatory=$false)]
    [string]$PgoProfileDir,

    [Parameter(Mandatory=$false)]
    [string]$PgoUse,

    [Parameter(Mandatory=$false)]
    [switch]$Lto,

    [Parameter(Mandatory=$false)]
    [switch]$AlignFunctions,

    [Parameter(Mandatory=$false)]
    [switch]$ModelV2b,

    [Parameter(Mandatory=$false)]
    [string]$ModelPin,

    # Research: NNUE accumulator width (native -DMAKHOS_NNUE_FEATURE_WIDTH); 0 keeps 128.
    [Parameter(Mandatory=$false)]
    [int]$FeatureWidth = 0,

    [Parameter(Mandatory=$false)]
    [switch]$TbWinBand,

    [Parameter(Mandatory=$false)]
    [switch]$SkipV1Prereqs
)

$ErrorActionPreference = 'Stop'

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$ProjectRoot = (Resolve-Path -LiteralPath (Join-Path $ScriptDir '..\..')).Path
$BuildRoot = [IO.Path]::GetFullPath((Join-Path $ProjectRoot 'build'))

# The strict key repair, the tablebase draw cutoff, reverse futility, the
# null-move evaluation guard, log-formula LMR, the bounded history malus and
# native Lazy SMP are strength candidates: each builds only
# nnue_search_candidate into its own directory.
$CandidateSwitches = @()
if ($StrictSearchKey) { $CandidateSwitches += 'StrictSearchKey' }
if ($TablebaseClockless) { $TablebaseWdl = $true }
if ($TablebaseWdl) { $TablebaseDrawCutoff = $true }
if ($TablebaseDrawCutoff) { $CandidateSwitches += 'TablebaseDrawCutoff' }
if ($TablebaseWdl) { $CandidateSwitches += 'TablebaseWdl' }
if ($TablebaseClockless) { $CandidateSwitches += 'TablebaseClockless' }
if ($ReverseFutility) { $CandidateSwitches += 'ReverseFutility' }
if ($NullEvalGuard) { $CandidateSwitches += 'NullEvalGuard' }
if ($LogLmr) { $CandidateSwitches += 'LogLmr' }
if ($HistoryMalus) { $CandidateSwitches += 'HistoryMalus' }
if ($Singular) { $CandidateSwitches += 'Singular' }
if ($NullVerify) { $CandidateSwitches += 'NullVerify' }
if ($TtClocklessKey) { $CandidateSwitches += 'TtClocklessKey' }
if ($TtCluster16) { $CandidateSwitches += 'TtCluster16' }
if ($NnueFastAvx2) { $CandidateSwitches += 'NnueFastAvx2' }
if ($NnueU2) { $CandidateSwitches += 'NnueU2' }
if ($NnueU3) { $CandidateSwitches += 'NnueU3' }
if ($NnueBuckets -gt 0) { $CandidateSwitches += 'NnueBuckets' }
if ($LazySmp) { $CandidateSwitches += 'LazySmp' }
if ($Tunable) { $CandidateSwitches += 'Tunable' }
if ($SmartTime) { $CandidateSwitches += 'SmartTime' }
if ($SmartTimeV2) { $CandidateSwitches += 'SmartTimeV2' }
if ($QsearchFast) { $CandidateSwitches += 'QsearchFast' }
if ($NmpZugVerify) { $CandidateSwitches += 'NmpZugVerify' }
if ($SmpFrontierVote) { $CandidateSwitches += 'SmpFrontierVote' }
if ($SmpNmpTaintVerify) { $CandidateSwitches += 'SmpNmpTaintVerify' }
if ($CorrHist) { $CandidateSwitches += 'CorrHist' }
if ($CorrHistRaw) { $CandidateSwitches += 'CorrHistRaw' }
if ($ContHist) { $CandidateSwitches += 'ContHist' }
if ($HistDecay) { $CandidateSwitches += 'HistDecay' }
if ($AdaptiveNmp) { $CandidateSwitches += 'AdaptiveNmp' }
if ($CutNodeLmr) { $CandidateSwitches += 'CutNodeLmr' }
if ($HistLmr) { $CandidateSwitches += 'HistLmr' }
if ($HistLmrDiv -gt 0) { $CandidateSwitches += 'HistLmrDiv' }
if ($HistLmrMax -gt 0) { $CandidateSwitches += 'HistLmrMax' }
if ($HistLmrBias -ne 0) { $CandidateSwitches += 'HistLmrBias' }
if ($SpeedPackV2) { $CandidateSwitches += 'SpeedPackV2' }
if ($SpeedPackV3B) { $SpeedPackV3 = $true }
if ($SpeedPackV3) { $CandidateSwitches += 'SpeedPackV3' }
if ($SpeedPackV3B) { $CandidateSwitches += 'SpeedPackV3B' }
if ($PersistentSmpPool) { $CandidateSwitches += 'PersistentSmpPool' }
if ($IsaTier -ne 'baseline') { $CandidateSwitches += 'IsaTier' }
if ($PgoGenerate) { $CandidateSwitches += 'PgoGenerate' }
if ($PgoUse) { $CandidateSwitches += 'PgoUse' }
if ($Lto) { $CandidateSwitches += 'Lto' }
if ($AlignFunctions) { $CandidateSwitches += 'AlignFunctions' }
if ($ModelV2b) { $CandidateSwitches += 'ModelV2b' }
# -ModelPin <header> pins any other model (tools/nnue2/model_pin.py writes the
# header; the compiler gets it with -include). Like -ModelV2b it builds
# nnue_search_candidate and endgame_c4 only.
if ($ModelPin) { $CandidateSwitches += 'ModelPin' }
if ($FeatureWidth) { $CandidateSwitches += 'FeatureWidth' }
if ($ModelPin -and $ModelV2b) { throw 'Pin one model: -ModelPin or -ModelV2b, not both.' }
if ($PgoGenerate -and $PgoUse) { throw 'Specify -PgoGenerate or -PgoUse, not both.' }
if ($PgoProfileDir -and -not $PgoGenerate) { throw '-PgoProfileDir requires -PgoGenerate.' }
if ($PgoUse) {
    $PgoUse = (Resolve-Path -LiteralPath $PgoUse).Path
    if (-not (Test-Path -LiteralPath $PgoUse -PathType Leaf)) {
        throw "PGO profile file not found: $PgoUse"
    }
}
if ($IsaTier -eq 'cpuid' -and $Variant -ne 'cpuid') {
    throw "IsaTier 'cpuid' is supported only with -Variant cpuid."
}
if ($Variant -eq 'cpuid' -and $IsaTier -notin @('baseline', 'cpuid')) {
    throw "Variant cpuid must use baseline or cpuid IsaTier."
}
# The C4 TB win band (repetition-limited TB WIN leaves) builds only endgame_c4.
if ($TbWinBand -and $Variant -ne 'endgame_c4') { throw 'TbWinBand is supported only for endgame_c4.' }
if ($TbWinBand -and -not $OutputDirectory) { throw 'TbWinBand requires an explicit candidate OutputDirectory.' }
$C4ReproSwitches = @('SpeedPackV3', 'SpeedPackV3B', 'IsaTier', 'PgoGenerate', 'PgoUse', 'Lto', 'AlignFunctions')
$C4AllowedSwitches = @('ModelV2b', 'ModelPin', 'FeatureWidth', 'NnueU2', 'NnueU3', 'NnueBuckets') + $C4ReproSwitches
foreach ($CandidateSwitch in $CandidateSwitches) {
    if ($CandidateSwitch -eq 'IsaTier' -and $Variant -eq 'cpuid') { continue }
    if ($CandidateSwitch -in $C4AllowedSwitches -and $Variant -eq 'endgame_c4') {
        if ($CandidateSwitch -in $C4ReproSwitches) {
            if (-not $OutputDirectory) {
                throw "$CandidateSwitch on endgame_c4 requires an explicit candidate OutputDirectory."
            }
            $CandidateDir = [IO.Path]::GetFullPath($OutputDirectory)
            $ProtectedC4Dir = [IO.Path]::GetFullPath((Join-Path $BuildRoot 'native_endgame_c4'))
            if ($CandidateDir.TrimEnd([IO.Path]::DirectorySeparatorChar).Equals($ProtectedC4Dir, [StringComparison]::OrdinalIgnoreCase)) {
                throw "$CandidateSwitch must not target the immutable native_endgame_c4 directory."
            }
        }
        continue
    }
    if ($Variant -ne 'nnue_search_candidate') {
        throw "$CandidateSwitch is supported only for nnue_search_candidate."
    }
    if (-not $OutputDirectory) {
        throw "$CandidateSwitch requires an explicit candidate OutputDirectory."
    }
    $CandidateDir = [IO.Path]::GetFullPath($OutputDirectory)
    $ReleaseDir = [IO.Path]::GetFullPath((Join-Path $BuildRoot 'nnue_search_v1_r5'))
    if ($CandidateDir.TrimEnd([IO.Path]::DirectorySeparatorChar).Equals($ReleaseDir, [StringComparison]::OrdinalIgnoreCase)) {
        throw "$CandidateSwitch must not target the production NNUE directory."
    }
}

function Resolve-CompilerExecutable {
    param(
        [string]$EnvVarName,
        [string[]]$CommandNames,
        [string[]]$FallbackPaths,
        [switch]$PreferMsvcTarget
    )
    if ($EnvVarName) {
        $EnvValue = [Environment]::GetEnvironmentVariable($EnvVarName)
        if ($EnvValue -and (Test-Path -LiteralPath $EnvValue -PathType Leaf)) {
            return (Resolve-Path -LiteralPath $EnvValue).Path
        }
    }
    $PathCandidates = @()
    foreach ($Name in $CommandNames) {
        $Found = @(Get-Command -Name $Name -All -ErrorAction SilentlyContinue)
        foreach ($Item in $Found) {
            if ($Item.Source -and (Test-Path -LiteralPath $Item.Source -PathType Leaf)) {
                $PathCandidates += $Item.Source
            }
        }
    }
    if ($PathCandidates.Count -gt 0) {
        if ($PreferMsvcTarget) {
            foreach ($Candidate in $PathCandidates) {
                if ($Candidate -notmatch '(?i)\\msys64\\(mingw|ucrt|clang)') {
                    return $Candidate
                }
            }
        }
        return $PathCandidates[0]
    }
    foreach ($Fallback in $FallbackPaths) {
        if ($Fallback -and (Test-Path -LiteralPath $Fallback -PathType Leaf)) {
            return $Fallback
        }
    }
    return $FallbackPaths[0]
}

$ClangCompiler = Resolve-CompilerExecutable -EnvVarName 'FREED_CLANG' -CommandNames @('clang', 'clang.exe') -PreferMsvcTarget -FallbackPaths @(
    'C:\Program Files\LLVM\bin\clang.exe',
    'C:\msys64\clang64\bin\clang.exe',
    'C:\msys64\ucrt64\bin\clang.exe'
)
$GccCompiler = Resolve-CompilerExecutable -EnvVarName 'FREED_GCC' -CommandNames @('gcc', 'gcc.exe') -FallbackPaths @(
    'C:\msys64\mingw64\bin\gcc.exe',
    'C:\msys64\ucrt64\bin\gcc.exe'
)

$ExpectedAcceptedSha256 = 'FEEDD39CF16E5F5ABC236452BE897ABE1ECF26B8BA7ADCDA4A25022B868C3DDD'
$ExpectedModelSha256 = '07B9AB0F83E253CB74B2ACD2BD5291F5F91EB086E042790F33EA0A8C0914164C'
$ExpectedContractSha256 = '68CCA3E4FB46B1C6FA9F45FF34875E0D1ACE396881BB1D2E175CBA5D43E91FBF'
# The model the search candidate pins: KEEP v1 by default, NNUE V2 v2b with
# -ModelV2b, or the model named in the -ModelPin header.
$PinnedModelSha256 = if ($ModelV2b) { 'BC2B36CF5FB04942CC63CE5D0C2E95FA18FCE2CADF88558920901C5DC65A0D42' } else { $ExpectedModelSha256 }
if ($ModelPin) {
    $ModelPin = (Resolve-Path -LiteralPath $ModelPin).Path
    $PinText = [IO.File]::ReadAllText($ModelPin)
    if ($PinText -notmatch '#define MAKHOS_NNUE_PIN_MODEL_SHA256_TEXT "([0-9A-F]{64})"') {
        throw "Model pin header names no model SHA-256: $ModelPin"
    }
    $PinnedModelSha256 = $Matches[1]
}

function Assert-Prerequisites {
    param([string]$VariantName)

    if (-not (Test-Path -LiteralPath $ClangCompiler -PathType Leaf)) {
        throw "LLVM Clang is unavailable: $ClangCompiler"
    }

    if ($SkipV1Prereqs) {
        return
    }

    $Accepted = Join-Path $ProjectRoot 'build\makhos_native_accepted.dll'
    $Model = Join-Path $ProjectRoot 'build\nnue_quantized_v1\model_a.mknnue'
    $Contract = Join-Path $ProjectRoot 'build\nnue_phase1_evidence\quantization_contract_v2.json'

    if (-not (Test-Path -LiteralPath $Accepted -PathType Leaf)) {
        throw "Accepted DLL is missing: $Accepted"
    }
    if ((Get-FileHash -Algorithm SHA256 -LiteralPath $Accepted).Hash -ne $ExpectedAcceptedSha256) {
        throw "Accepted DLL identity differs; refusing $VariantName build."
    }

    if (-not (Test-Path -LiteralPath $Model -PathType Leaf)) {
        throw "Quantized KEEP model is missing: $Model"
    }
    if ((Get-FileHash -Algorithm SHA256 -LiteralPath $Model).Hash -ne $ExpectedModelSha256) {
        throw "Quantized KEEP model identity differs; refusing $VariantName build."
    }

    if (-not (Test-Path -LiteralPath $Contract -PathType Leaf)) {
        throw "Quantization contract is missing: $Contract"
    }
    if ((Get-FileHash -Algorithm SHA256 -LiteralPath $Contract).Hash -ne $ExpectedContractSha256) {
        throw "Quantization contract identity differs; refusing $VariantName build."
    }
}

function Invoke-NativeBuild {
    $Compilers = @($ClangCompiler, $GccCompiler)
    $Compiler = $Compilers | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    if (-not $Compiler) {
        throw 'No supported C compiler found (looked for MinGW GCC and LLVM Clang).'
    }

    if ($VerifyOnly) {
        Write-Output "Native compiler verified: $Compiler"
        return
    }

    $Source = Join-Path $ProjectRoot 'native\makhos_native.c'
    $Output = Join-Path $BuildRoot 'makhos_native.exe'
    $Library = Join-Path $BuildRoot 'makhos_native.dll'
    $TablebaseSource = Join-Path $ProjectRoot 'native\makhos_tb4.c'
    $TablebaseOutput = Join-Path $BuildRoot 'makhos_tb4.exe'
    $FiveTablebaseSource = Join-Path $ProjectRoot 'native\makhos_tb5.c'
    $FiveTablebaseOutput = Join-Path $BuildRoot 'makhos_tb5.exe'
    $SixTablebaseSource = Join-Path $ProjectRoot 'native\makhos_tb6.c'
    $SixTablebaseOutput = Join-Path $BuildRoot 'makhos_tb6.exe'

    New-Item -ItemType Directory -Force -Path $BuildRoot | Out-Null

    & $Compiler -O3 -march=native -std=c17 -Wall -Wextra -Werror -Wno-unused-function $Source -o $Output
    if ($LASTEXITCODE -ne 0) { throw "Native build failed with exit code $LASTEXITCODE" }

    & $Compiler -O3 -march=native -std=c17 -Wall -Wextra -Werror -Wno-unused-function -shared -DMAKHOS_NO_MAIN $Source -o $Library
    if ($LASTEXITCODE -ne 0) { throw "Native library build failed with exit code $LASTEXITCODE" }

    & $Compiler -O3 -std=c17 -Wall -Wextra -Werror -Wno-unused-function $TablebaseSource -o $TablebaseOutput
    if ($LASTEXITCODE -ne 0) { throw "Four-piece tablebase build failed with exit code $LASTEXITCODE" }

    & $Compiler -O3 -std=c17 -Wall -Wextra -Werror -Wno-unused-function -fopenmp $FiveTablebaseSource -o $FiveTablebaseOutput
    if ($LASTEXITCODE -ne 0) { throw "Five-piece tablebase build failed with exit code $LASTEXITCODE" }

    & $Compiler -O3 -std=c17 -Wall -Wextra -Werror -Wno-unused-function -fopenmp $SixTablebaseSource -o $SixTablebaseOutput
    if ($LASTEXITCODE -ne 0) { throw "Six-piece tablebase build failed with exit code $LASTEXITCODE" }

    Write-Output "Built $Output"
    Write-Output "Built $Library"
    Write-Output "Built $TablebaseOutput"
    Write-Output "Built $FiveTablebaseOutput"
    Write-Output "Built $SixTablebaseOutput"
}

function Get-IsaTierSpec {
    param([string]$Tier)
    switch ($Tier) {
        'baseline' {
            return @{
                ArchFlags = @('-march=x86-64')
                VectorTarget = 'AVX2 function attributes in a baseline x86-64 DLL'
            }
        }
        'x86-64' {
            return @{
                ArchFlags = @('-march=x86-64', '-DMAKHOS_ISA_TIER=0', '-DMAKHOS_NNUE_ALLOW_NON_AVX2=1')
                VectorTarget = 'Universal x86-64 baseline (scalar NNUE fallback)'
            }
        }
        'sse41-popcnt' {
            return @{
                ArchFlags = @('-march=x86-64-v2', '-DMAKHOS_ISA_TIER=1', '-DMAKHOS_NNUE_ALLOW_NON_AVX2=1')
                VectorTarget = 'Universal x86-64-v2 (SSE4.1 + POPCNT)'
            }
        }
        'avx2' {
            return @{
                ArchFlags = @('-march=x86-64-v3', '-mno-bmi2', '-DMAKHOS_ISA_TIER=2', '-DMAKHOS_USE_PEXT=0')
                VectorTarget = 'Universal x86-64-v3 without BMI2 (AVX2 + BMI1 + POPCNT; safe for Zen 1/2)'
            }
        }
        'bmi2' {
            return @{
                ArchFlags = @('-march=x86-64-v3', '-DMAKHOS_ISA_TIER=3', '-DMAKHOS_USE_PEXT=1')
                VectorTarget = 'Universal x86-64-v3 (AVX2 + BMI1 + fast BMI2/PEXT + POPCNT)'
            }
        }
        'avxvnni' {
            return @{
                ArchFlags = @('-march=x86-64-v3', '-mavxvnni', '-DMAKHOS_ISA_TIER=4', '-DMAKHOS_USE_PEXT=1')
                VectorTarget = 'Universal x86-64-v3 + AVX-VNNI (256-bit vpdpbusd + fast BMI2/PEXT)'
            }
        }
        'avx512vnni' {
            return @{
                ArchFlags = @('-march=x86-64-v4', '-mavx512vnni', '-DMAKHOS_ISA_TIER=5', '-DMAKHOS_USE_PEXT=1')
                VectorTarget = 'Universal x86-64-v4 + AVX-512 VNNI (512-bit ZMM + vpdpbusd + fast BMI2/PEXT)'
            }
        }
        'znver3' {
            return @{
                ArchFlags = @('-march=znver3', '-DMAKHOS_ISA_TIER=3', '-DMAKHOS_USE_PEXT=1')
                VectorTarget = 'Local AMD Zen 3 tuned (znver3: AVX2 + BMI1 + fast BMI2/PEXT + POPCNT)'
            }
        }
        default {
            throw "Unsupported ISA tier: $Tier"
        }
    }
}

function Invoke-NnueReproducibleBuild {
    param(
        [string]$VariantName,
        [string]$DefaultDir,
        [string]$FileName,
        [string]$Format,
        [string]$SourcePath,
        [string[]]$ExtraSources = @(),
        [string[]]$Flags,
        [scriptblock]$BuildPayload,
        [switch]$SkipArtifactPrereqs,
        [switch]$SkipSearchManifestMetadata
    )

    if ($SkipArtifactPrereqs) {
        if (-not (Test-Path -LiteralPath $ClangCompiler -PathType Leaf)) {
            throw "LLVM Clang is unavailable: $ClangCompiler"
        }
    } else {
        Assert-Prerequisites -VariantName $VariantName
    }

    $EffectiveOutDir = if ($OutputDirectory) { $OutputDirectory } else { Join-Path $ProjectRoot $DefaultDir }
    $ResolvedOutput = [IO.Path]::GetFullPath($EffectiveOutDir)
    if (-not $ResolvedOutput.StartsWith($BuildRoot + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
        throw "$VariantName output must stay inside the project build directory."
    }

    if ($VerifyOnly) {
        Write-Output "$VariantName prerequisites and path verified: $ResolvedOutput"
        return
    }

    $ReproA = Join-Path $ResolvedOutput 'repro_a'
    $ReproB = Join-Path $ResolvedOutput 'repro_b'
    $CandidateA = Join-Path $ReproA $FileName
    $CandidateB = Join-Path $ReproB $FileName
    $Final = Join-Path $ResolvedOutput $FileName
    $Manifest = Join-Path $ResolvedOutput 'build_manifest.json'

    New-Item -ItemType Directory -Force -Path $ReproA, $ReproB | Out-Null

    $CompileSources = @($SourcePath) + $ExtraSources
    foreach ($Candidate in @($CandidateA, $CandidateB)) {
        & $ClangCompiler @Flags @CompileSources '-o' $Candidate
        if ($LASTEXITCODE -ne 0) {
            throw "$VariantName build failed with exit code $LASTEXITCODE"
        }
    }

    $HashA = (Get-FileHash -Algorithm SHA256 -LiteralPath $CandidateA).Hash
    $HashB = (Get-FileHash -Algorithm SHA256 -LiteralPath $CandidateB).Hash
    if ($HashA -ne $HashB) {
        throw "Reproducible $VariantName builds are not byte-identical."
    }

    if (Test-Path -LiteralPath $Final -PathType Leaf) {
        if ((Get-FileHash -Algorithm SHA256 -LiteralPath $Final).Hash -ne $HashA) {
            throw "Existing $VariantName binary differs; refusing to overwrite it."
        }
    } else {
        Copy-Item -LiteralPath $CandidateA -Destination $Final
    }

    $Payload = & $BuildPayload $Final $HashA
    if (-not $SkipSearchManifestMetadata) {
        if ($StrictSearchKey) {
            $Payload['search_key_encoding'] = 'strict-xor-v1'
            $Payload['candidate_reason'] = 'Reject deterministic king/clock TT aliases'
        }
        if ($TablebaseDrawCutoff) {
            $Payload['tablebase_draw_cutoff'] = 'exact-draw-v1'
            $Payload['tablebase_draw_reason'] = 'Return exact TB4-6 draws at non-root main-search nodes'
        }
        if ($TablebaseWdl) {
            $Payload['tablebase_wdl_cutoff'] = 'exact-wdl-clock0-band-v1'
            $Payload['tablebase_wdl_reason'] = 'Return exact TB4-6 wins and losses as a score band at non-root main-search nodes whose no-progress clock is 0'
        }
        if ($TablebaseClockless) {
            $Payload['tablebase_clockless'] = 'clockless-wdl-distance-v1'
            $Payload['tablebase_clockless_reason'] = 'Clock-off (invincible2) searches may attach the clockless 2-6 piece WDL + distance tables; a WIN/LOSS scores the band minus plies to the end of the game from the root'
        }
        if ($ReverseFutility) {
            $Payload['reverse_futility'] = 'guarded-rfp-v1'
            $Payload['reverse_futility_reason'] = 'Return beta at guarded shallow null-window nodes whose static evaluation clears it by a depth margin'
        }
        if ($NullEvalGuard) {
            $Payload['null_move_guard'] = 'null-window-static-eval-v1'
            $Payload['null_move_guard_reason'] = 'Try null move only at null-window nodes whose static evaluation reaches beta'
        }
        if ($LogLmr) {
            $Payload['late_move_reduction'] = 'log-table-v1'
            $Payload['late_move_reduction_reason'] = 'Reduce quiet late moves by floor(0.75 + ln(depth) * ln(move number) / 2.25)'
        }
        if ($HistoryMalus) {
            $Payload['quiet_history'] = 'gravity-malus-v1'
            $Payload['quiet_history_reason'] = 'Bound quiet history with the gravity update and lower quiet moves searched before a quiet cutoff'
        }
        if ($Singular) {
            $Payload['singular_extension'] = 'half-depth-verify-v1'
            $Payload['singular_extension_reason'] = 'Extend the TT move one ply when every other move fails low against tt_score - 2 * depth at half depth (depth >= 6)'
        }
        if ($NullVerify) {
            $Payload['null_move_verification'] = 'reduced-search-depth3-v1'
            $Payload['null_move_verification_reason'] = 'At depth 3 and more, accept a null-move fail high only when a reduced null-window search of the real moves without null move also reaches beta'
        }
        if ($TtClocklessKey) {
            $Payload['tt_clockless_key'] = 'zero-flag-v1'
            $Payload['tt_clockless_key_reason'] = 'While the clock rule is off the transposition key keeps only whether the line clock is zero, so entries survive from one root to the next'
        }
        if ($NnueFastAvx2) {
            $Payload['nnue_fast_avx2'] = 'mulhrs-4row-i16upd-lut-v1'
            $Payload['nnue_fast_avx2_reason'] = 'Bit-exact AVX2 NNUE hot path: 16-lane mulhrs L0, 4-row tiled division-free L1, direct 16-lane int16 parent-to-child updates, and precomputed atanh LUT'
        }
        if ($NnueU2) {
            $Payload['nnue_u2'] = if ($NnueBuckets -gt 1) { "pairwise-crelu-psqt-q128-b$NnueBuckets-v3" } else { 'pairwise-crelu-psqt-q128-v2' }
            $Payload['nnue_u2_reason'] = 'MKNNUE2/MKNNUE3 architecture: FT=256 pairwise clipped-ReLU (mulhrs), L1 CReLU Q128, optional piece-count output buckets, and incremental PSQT linear skip'
        }
        if ($NnueU3) {
            $Payload['nnue_u3'] = 'pair256-diag-921-v3'
            $Payload['nnue_u3_reason'] = '921-feature diagonal-neighbour pair NNUE (128 piece + 9 clock + 784 occupied adjacent diagonal edges) with incremental edge delta updates'
        }
        if ($ModelPin) {
            $Payload['model_pin'] = $ModelPin
            $Payload['model_pin_sha256'] = (Get-FileHash -Algorithm SHA256 -LiteralPath $ModelPin).Hash
        }
        if ($Tunable) {
            $Payload['tunable'] = 'tune-file-v1'
            $Payload['tunable_reason'] = 'SPSA build: LMR base/divisor, deep null reduction/depth and the history bonus are read once per process from <dll>.tune'
        }
        if ($SmartTime) {
            $Payload['smart_time'] = 'soft-nodetm-v1'
            $Payload['smart_time_reason'] = 'Soft/hard iterative-deepening deadline with root nodeTM, best-move instability, falling-eval extension, and proven-score early stop'
        }
        if ($SmartTimeV2) {
            $Payload['smart_time_v2'] = 'phase-frontload-iterpred-v2'
            $Payload['smart_time_v2_reason'] = 'SmartTime v2: front-loaded 11-16p middlegame clock curve + next-iteration hard-cap abort prediction + dominant-move early bank + faster proven-score exit'
        }
        if ($QsearchFast) {
            $Payload['qsearch_fast'] = 'capture-exists-fast-geom-v1'
            $Payload['qsearch_fast_reason'] = 'Bit-exact qsearch fast-path: skip full quiet move generation at quiet qsearch leaves via capture-existence + fast man/king geometry + fast quiet mobility'
        }
        if ($NmpZugVerify) {
            $Payload['nmp_zug_verify'] = 'stockfish-nmp-minply-d14-p12-s8-v1'
            $Payload['nmp_zug_verify_reason'] = 'Stockfish-style same-side nmp_min_ply lockout (ply + 8, bounded to ply <= 12) inside MAKHOS_NULL_VERIFY at depth >= 14 to prevent chained null-move zugzwang hallucinations without deep-tree depth collapse'
        }
        if ($SmpFrontierVote) {
            $Payload['smp_frontier_vote'] = 'stockfish-frontier-consensus-v2'
            $Payload['smp_frontier_vote_reason'] = 'Stockfish-inspired Lazy SMP worker voting (no 1T warmup): proven TB/mate win rescue + non-losing depth frontier (max_d - 1) consensus weighted by (score - min_sc + 14) * depth * tier'
        }
        if ($LazySmp) {
            $Payload['smp'] = 'lazy-smp-lockless-v1'
            $Payload['smp_reason'] = 'All Threads search from the root over one lockless shared TT; helpers skip depths by worker index; worker zero returns the result'
        }
        if ($SpeedPackV3) {
            $Payload['speed_pack_v3'] = 'sp3-setA-v1'
            $Payload['speed_pack_v3_reason'] = 'Bit-exact SpeedPack v3 Set A: inline ISA NNUE + 16-YMM update + 64B alignment + 2MiB Large Pages + skip dup TT stores + dense TB6 + C4 overhaul + OPT:REF/ICF + 32B function align'
        }
        if ($SpeedPackV3B) {
            $Payload['speed_pack_v3b'] = 'sp3-setB-v1'
            $Payload['speed_pack_v3b_reason'] = 'Bit-exact SpeedPack v3 Set B: load-time CoAct permute_net + fused register-resident leaf eval + U3 empty-edge filter + inline TB/rep fast-path + deferred movegen/staged quiet TT/lazy pick + PEXT/Magic king rays + move arena'
        }
        if ($PersistentSmpPool) {
            $Payload['persistent_smp_pool'] = 'win32-srw-pool-v1'
            $Payload['persistent_smp_pool_reason'] = 'Persistent Lazy SMP worker thread pool (caller=worker 0, parallel prepare, relaxed stop poll, worker-0 QPC)'
        }
        if ($IsaTier -ne 'baseline') {
            $Payload['isa_tier'] = $IsaTier
        }
        if ($PgoGenerate) {
            $Payload['pgo_mode'] = 'generate'
        }
        if ($PgoUse) {
            $Payload['pgo_mode'] = 'use'
            $Payload['pgo_profile'] = $PgoUse
            $Payload['pgo_profile_sha256'] = (Get-FileHash -Algorithm SHA256 -LiteralPath $PgoUse).Hash
        }
        if ($Lto) {
            $Payload['lto'] = 'thin'
        }
        if ($AlignFunctions) {
            $Payload['align_functions'] = 32
        }
        if ($CandidateSwitches.Count -gt 0) {
            $CandidateSources = @('native/makhos_native_nnue.c', 'native/makhos_native.c', 'native/makhos_types.h', 'native/makhos_format.h', 'native/makhos_nnue_scalar.c', 'native/makhos_nnue_incremental.c', 'native/makhos_nnue_avx2.c', 'native/makhos_nnue_avx2_update.c')
            # Only the draw cutoff includes the tablebase header; the other
            # candidates keep the original source list.
            if ($TablebaseDrawCutoff) { $CandidateSources += 'native/makhos_endgame_tb.h' }
            if ($TablebaseClockless) { $CandidateSources += 'native/makhos_tbc_probe.c' }
            $Payload['source_files_sha256'] = [ordered]@{}
            foreach ($RelativeSource in $CandidateSources) {
                $Payload['source_files_sha256'][$RelativeSource] = (Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $ProjectRoot $RelativeSource)).Hash
            }
        }
    }
    $Encoded = ($Payload | ConvertTo-Json -Depth 4) + "`n"

    if (Test-Path -LiteralPath $Manifest -PathType Leaf) {
        $existingRaw = [IO.File]::ReadAllText($Manifest)
        if ($existingRaw -ne $Encoded) {
            $existingObj = $existingRaw | ConvertFrom-Json
            $currentObj = $Encoded | ConvertFrom-Json
            $differs = $false
            foreach ($prop in $Payload.Keys) {
                $valExisting = ($existingObj.$prop | ConvertTo-Json -Compress)
                $valCurrent = ($currentObj.$prop | ConvertTo-Json -Compress)
                if ($valExisting -ne $valCurrent) {
                    $differs = $true
                    break
                }
            }
            if ($differs) {
                throw "Existing $VariantName build manifest differs; refusing to overwrite it."
            }
        }
    } else {
        [IO.File]::WriteAllText($Manifest, $Encoded, [Text.UTF8Encoding]::new($false))
    }

    $Payload | ConvertTo-Json -Depth 4
}

function Invoke-EndgameBuild {
    param(
        [string]$Subdir,
        [string]$DllName,
        [string[]]$Sources,
        [string[]]$Define = @()
    )

    if (-not (Test-Path -LiteralPath $ClangCompiler -PathType Leaf)) {
        throw 'LLVM clang is required'
    }

    $OutDir = if ($OutputDirectory) { [IO.Path]::GetFullPath($OutputDirectory) } else { Join-Path $BuildRoot $Subdir }
    if ($VerifyOnly) {
        Write-Output "Endgame build verified: $OutDir"
        return
    }

    New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
    $DllPath = Join-Path $OutDir $DllName

    $Flags = @('-O2', '-std=c17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-shared')
    if ($Define) {
        $Flags += $Define
    }

    $ResolvedSources = $Sources | ForEach-Object { Join-Path $ProjectRoot $_ }
    & $ClangCompiler @Flags $ResolvedSources -o $DllPath
    if ($LASTEXITCODE -ne 0) {
        throw "Endgame build $Subdir failed with exit code $LASTEXITCODE"
    }

    Get-FileHash -Algorithm SHA256 $DllPath
}

switch ($Variant) {
    'native' {
        Invoke-NativeBuild
    }
    'nnue_scalar' {
        $Src = (Resolve-Path -LiteralPath (Join-Path $ProjectRoot 'native\makhos_nnue_scalar.c')).Path
        $Flags = @('-O3', '-march=native', '-std=c17', '-Wall', '-Wextra', '-Werror', '-shared', '-Wl,/Brepro')
        Invoke-NnueReproducibleBuild -VariantName 'scalar' -DefaultDir 'build\nnue_scalar_v1' -FileName 'makhos_nnue_scalar_oracle_v1.dll' -Format 'thai-makhos-nnue-scalar-build-v1' -SourcePath $Src -Flags $Flags -BuildPayload {
            param($Final, $Hash)
            [ordered]@{
                format = 'thai-makhos-nnue-scalar-build-v1'
                verdict = 'PASS'
                source = $Src
                source_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $Src).Hash
                compiler = $ClangCompiler
                compiler_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $ClangCompiler).Hash
                compiler_version = (@(& $ClangCompiler --version)[0]).Trim()
                flags = $Flags
                reproducible_builds = 2
                byte_identical = $true
                scalar_oracle = $Final
                scalar_oracle_bytes = (Get-Item -LiteralPath $Final).Length
                scalar_oracle_sha256 = $Hash
                accepted_library_sha256 = $ExpectedAcceptedSha256
                quantization_contract_sha256 = $ExpectedContractSha256
                quantized_model_sha256 = $ExpectedModelSha256
                playing_path_changed = $false
            }
        }
    }
    'nnue_incremental' {
        $Src = (Resolve-Path -LiteralPath (Join-Path $ProjectRoot 'native\makhos_nnue_incremental.c')).Path
        $ScalarSrc = (Resolve-Path -LiteralPath (Join-Path $ProjectRoot 'native\makhos_nnue_scalar.c')).Path
        $Flags = @('-O3', '-march=native', '-std=c17', '-Wall', '-Wextra', '-Werror', '-shared', '-Wl,/Brepro')
        Invoke-NnueReproducibleBuild -VariantName 'incremental' -DefaultDir 'build\nnue_incremental_v1' -FileName 'makhos_nnue_incremental_oracle_v1.dll' -Format 'thai-makhos-nnue-incremental-build-v1' -SourcePath $Src -Flags $Flags -BuildPayload {
            param($Final, $Hash)
            [ordered]@{
                format = 'thai-makhos-nnue-incremental-build-v1'
                verdict = 'PASS'
                source = $Src
                source_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $Src).Hash
                scalar_source = $ScalarSrc
                scalar_source_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $ScalarSrc).Hash
                compiler = $ClangCompiler
                compiler_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $ClangCompiler).Hash
                compiler_version = (@(& $ClangCompiler --version)[0]).Trim()
                flags = $Flags
                reproducible_builds = 2
                byte_identical = $true
                incremental_oracle = $Final
                incremental_oracle_bytes = (Get-Item -LiteralPath $Final).Length
                incremental_oracle_sha256 = $Hash
                accepted_library_sha256 = $ExpectedAcceptedSha256
                quantization_contract_sha256 = $ExpectedContractSha256
                quantized_model_sha256 = $ExpectedModelSha256
                playing_path_changed = $false
            }
        }
    }
    'nnue_avx2' {
        $Src = (Resolve-Path -LiteralPath (Join-Path $ProjectRoot 'native\makhos_nnue_avx2.c')).Path
        $IncSrc = (Resolve-Path -LiteralPath (Join-Path $ProjectRoot 'native\makhos_nnue_incremental.c')).Path
        $ScalarSrc = (Resolve-Path -LiteralPath (Join-Path $ProjectRoot 'native\makhos_nnue_scalar.c')).Path
        $Flags = @('-O3', '-march=x86-64', '-std=c17', '-Wall', '-Wextra', '-Werror', '-shared', '-Wl,/Brepro')
        Invoke-NnueReproducibleBuild -VariantName 'avx2' -DefaultDir 'build\nnue_avx2_v1' -FileName 'makhos_nnue_avx2_oracle_v1.dll' -Format 'thai-makhos-nnue-avx2-build-v1' -SourcePath $Src -Flags $Flags -BuildPayload {
            param($Final, $Hash)
            [ordered]@{
                format = 'thai-makhos-nnue-avx2-build-v1'
                verdict = 'PASS'
                source = $Src
                source_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $Src).Hash
                incremental_source = $IncSrc
                incremental_source_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $IncSrc).Hash
                scalar_source = $ScalarSrc
                scalar_source_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $ScalarSrc).Hash
                compiler = $ClangCompiler
                compiler_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $ClangCompiler).Hash
                compiler_version = (@(& $ClangCompiler --version)[0]).Trim()
                flags = $Flags
                vector_target = 'avx2 function attribute; baseline x86-64 DLL'
                reproducible_builds = 2
                byte_identical = $true
                avx2_oracle = $Final
                avx2_oracle_bytes = (Get-Item -LiteralPath $Final).Length
                avx2_oracle_sha256 = $Hash
                accepted_library_sha256 = $ExpectedAcceptedSha256
                quantization_contract_sha256 = $ExpectedContractSha256
                quantized_model_sha256 = $ExpectedModelSha256
                playing_path_changed = $false
            }
        }
    }
    'nnue_avx2_update' {
        $Src = (Resolve-Path -LiteralPath (Join-Path $ProjectRoot 'native\makhos_nnue_avx2_update.c')).Path
        $Avx2Src = (Resolve-Path -LiteralPath (Join-Path $ProjectRoot 'native\makhos_nnue_avx2.c')).Path
        $IncSrc = (Resolve-Path -LiteralPath (Join-Path $ProjectRoot 'native\makhos_nnue_incremental.c')).Path
        $Flags = @('-O3', '-march=x86-64', '-std=c17', '-Wall', '-Wextra', '-Werror', '-shared', '-Wl,/Brepro')
        Invoke-NnueReproducibleBuild -VariantName 'avx2_update' -DefaultDir 'build\nnue_avx2_update_v1' -FileName 'makhos_nnue_avx2_update_oracle_v1.dll' -Format 'thai-makhos-nnue-avx2-update-build-v1' -SourcePath $Src -Flags $Flags -BuildPayload {
            param($Final, $Hash)
            [ordered]@{
                format = 'thai-makhos-nnue-avx2-update-build-v1'
                verdict = 'PASS'
                source = $Src
                source_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $Src).Hash
                avx2_dense_source = $Avx2Src
                avx2_dense_source_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $Avx2Src).Hash
                incremental_source = $IncSrc
                incremental_source_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $IncSrc).Hash
                compiler = $ClangCompiler
                compiler_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $ClangCompiler).Hash
                compiler_version = (@(& $ClangCompiler --version)[0]).Trim()
                flags = $Flags
                vector_target = 'avx2 function attribute; baseline x86-64 DLL'
                reproducible_builds = 2
                byte_identical = $true
                avx2_update_oracle = $Final
                avx2_update_oracle_bytes = (Get-Item -LiteralPath $Final).Length
                avx2_update_oracle_sha256 = $Hash
                accepted_library_sha256 = $ExpectedAcceptedSha256
                quantization_contract_sha256 = $ExpectedContractSha256
                quantized_model_sha256 = $ExpectedModelSha256
                playing_path_changed = $false
            }
        }
    }
    'nnue_search_candidate' {
        $Src = (Resolve-Path -LiteralPath (Join-Path $ProjectRoot 'native\makhos_native_nnue.c')).Path
        $NatSrc = (Resolve-Path -LiteralPath (Join-Path $ProjectRoot 'native\makhos_native.c')).Path
        $UpdSrc = (Resolve-Path -LiteralPath (Join-Path $ProjectRoot 'native\makhos_nnue_avx2_update.c')).Path
        $TierSpec = Get-IsaTierSpec -Tier $IsaTier
        $Flags = @('-O3') + $TierSpec.ArchFlags + @('-std=c17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-shared', '-Wl,/Brepro')
        if ($StrictSearchKey) { $Flags += '-DMAKHOS_STRICT_SEARCH_POSITION_KEY=1' }
        if ($TablebaseDrawCutoff) { $Flags += '-DMAKHOS_SEARCH_TB_DRAW=1' }
        if ($TablebaseWdl) { $Flags += '-DMAKHOS_SEARCH_TB_WDL=1' }
        if ($TablebaseClockless) { $Flags += '-DMAKHOS_SEARCH_TB_CLOCKLESS=1' }
        if ($ReverseFutility) { $Flags += '-DMAKHOS_REVERSE_FUTILITY=1' }
        if ($NullEvalGuard) { $Flags += '-DMAKHOS_NULL_EVAL_GUARD=1' }
        if ($LogLmr) { $Flags += '-DMAKHOS_LMR_LOG=1' }
        if ($HistoryMalus) { $Flags += '-DMAKHOS_HISTORY_GRAVITY=1'; $Flags += '-DMAKHOS_HISTORY_MALUS=1' }
        if ($Singular) { $Flags += '-DMAKHOS_SINGULAR=1' }
        if ($NullVerify) { $Flags += '-DMAKHOS_NULL_VERIFY=1' }
        if ($TtClocklessKey) { $Flags += '-DMAKHOS_TT_CLOCKLESS_KEY=1' }
        if ($TtCluster16) { $Flags += '-DMAKHOS_TT_CLUSTER16=1' }
        if ($NnueFastAvx2) { $Flags += '-DMAKHOS_NNUE_FAST_AVX2=1' }
        if ($NnueU2) { $Flags += '-DMAKHOS_NNUE_U2=1' }
        if ($NnueU3) { $Flags += '-DMAKHOS_NNUE_U3=1' }
        if ($NnueBuckets -gt 0) { $Flags += "-DMAKHOS_NNUE_BUCKETS=$NnueBuckets" }
        if ($LazySmp) { $Flags += '-DMAKHOS_NATIVE_LAZY_SMP=1'; $Flags += '-DMAKHOS_NATIVE_LAZY_SMP_SKIP_DEPTH=1'; $Flags += '-DMAKHOS_SHARED_TT=1'; $Flags += '-DMAKHOS_LOCKLESS_TT=1' }
        if ($ModelV2b) { $Flags += '-DMAKHOS_NNUE_MODEL_V2B=1' }
        if ($ModelPin) { $Flags += '-include'; $Flags += $ModelPin }
        if ($Tunable) { $Flags += '-DMAKHOS_TUNABLE=1' }
        if ($SmartTime) { $Flags += '-DMAKHOS_SMART_TIME=1' }
        if ($SmartTimeV2) { $Flags += '-DMAKHOS_SMART_TIME_V2=1' }
        if ($QsearchFast) {
            $Flags += '-DMAKHOS_QSEARCH_CAPTURE_ONLY=1'
            $Flags += '-DMAKHOS_FAST_QUIET_MOBILITY=1'
            $Flags += '-DMAKHOS_QSEARCH_FAST_MAN_CAPTURE_GEOMETRY=1'
            $Flags += '-DMAKHOS_QSEARCH_FAST_KING_CAPTURE_GEOMETRY=1'
            $Flags += '-DMAKHOS_QSEARCH_FAST_CAPTURE_EXISTS=1'
            $Flags += '-DMAKHOS_QSEARCH_FAST_CAPTURE_EXISTS_MAN_GEOMETRY=1'
        }
        if ($NmpZugVerify) { $Flags += '-DMAKHOS_NMP_MIN_PLY_DEPTH=14' }
        if ($SmpFrontierVote) { $Flags += '-DMAKHOS_SMP_FRONTIER_VOTE=1' }
        if ($SmpNmpTaintVerify) {
            $Flags += '-DMAKHOS_NMP_TAINT_VERIFY=1'
            $Flags += '-DMAKHOS_NMP_TAINT_SMP_ONLY=1'
        }
        if ($CorrHist) { $Flags += '-DMAKHOS_CORR_HIST=1' }
        if ($CorrHistRaw) { $Flags += '-DMAKHOS_CORR_HIST=1'; $Flags += '-DMAKHOS_CORR_HIST_RAW=1' }
        if ($ContHist) { $Flags += '-DMAKHOS_CONT_HIST=1' }
        if ($HistDecay) { $Flags += '-DMAKHOS_HIST_DECAY=1' }
        if ($AdaptiveNmp) { $Flags += '-DMAKHOS_ADAPTIVE_NMP=1' }
        if ($CutNodeLmr) { $Flags += '-DMAKHOS_CUT_NODE_LMR=1' }
        if ($HistLmr) { $Flags += '-DMAKHOS_HIST_LMR=1' }
        if ($HistLmrDiv -gt 0) { $Flags += "-DMAKHOS_HIST_LMR_DIV=$HistLmrDiv" }
        if ($HistLmrMax -gt 0) { $Flags += "-DMAKHOS_HIST_LMR_MAX=$HistLmrMax" }
        if ($HistLmrBias -ne 0) { $Flags += "-DMAKHOS_HIST_LMR_BIAS=$HistLmrBias" }
        if ($SpeedPackV2) {
            $Flags += '-DMAKHOS_QSEARCH_CAPTURE_ONLY=1'
            $Flags += '-DMAKHOS_FAST_QUIET_MOBILITY=1'
            $Flags += '-DMAKHOS_QSEARCH_FAST_MAN_CAPTURE_GEOMETRY=1'
            $Flags += '-DMAKHOS_QSEARCH_FAST_KING_CAPTURE_GEOMETRY=1'
            $Flags += '-DMAKHOS_QSEARCH_FAST_CAPTURE_EXISTS=1'
            $Flags += '-DMAKHOS_QSEARCH_FAST_CAPTURE_EXISTS_MAN_GEOMETRY=1'
            $Flags += '-DMAKHOS_FAST_SEARCH_MOVEGEN=1'
            $Flags += '-DMAKHOS_TT_PREFETCH=1'
            $Flags += '-DMAKHOS_NNUE_SPARSE_L1=1'
        }
        if ($SpeedPackV3) {
            $Flags += '-DMAKHOS_SPEEDPACK_V3=1'
            $Flags += '-fno-math-errno'
            $Flags += '-Wl,/OPT:REF,/OPT:ICF'
            $Flags += '-mllvm'
            $Flags += '-align-all-functions=5'
        } elseif ($AlignFunctions) {
            $Flags += '-mllvm'
            $Flags += '-align-all-functions=5'
        }
        if ($SpeedPackV3B) { $Flags += '-DMAKHOS_SPEEDPACK_V3B=1' }
        if ($PersistentSmpPool) { $Flags += '-DMAKHOS_PERSISTENT_SMP_POOL=1' }
        if ($Lto) {
            $Flags += '-fuse-ld=lld'
            $Flags += '-flto=thin'
        }
        if ($PgoGenerate) {
            if ($PgoProfileDir) {
                $Flags += "-fprofile-generate=$PgoProfileDir"
            } else {
                $Flags += '-fprofile-generate'
            }
        }
        if ($PgoUse) {
            $Flags += "-fprofile-use=$PgoUse"
            $Flags += '-Wno-profile-instr-unprofiled'
            $Flags += '-Wno-profile-instr-out-of-date'
            $Flags += '-Wno-backend-plugin'
        }
        if ($FeatureWidth) { $Flags += "-DMAKHOS_NNUE_FEATURE_WIDTH=$FeatureWidth" }
        Invoke-NnueReproducibleBuild -VariantName 'search_candidate' -DefaultDir 'build\nnue_search_v1_r5' -FileName 'makhos_native_nnue_candidate_v1.dll' -Format 'thai-makhos-nnue-search-build-v1' -SourcePath $Src -Flags $Flags -BuildPayload {
            param($Final, $Hash)
            [ordered]@{
                format = 'thai-makhos-nnue-search-build-v1'
                verdict = 'PASS'
                source = $Src
                source_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $Src).Hash
                native_source = $NatSrc
                native_source_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $NatSrc).Hash
                update_source = $UpdSrc
                update_source_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $UpdSrc).Hash
                compiler = $ClangCompiler
                compiler_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $ClangCompiler).Hash
                compiler_version = (@(& $ClangCompiler --version)[0]).Trim()
                flags = $Flags
                vector_target = $TierSpec.VectorTarget
                reproducible_builds = 2
                byte_identical = $true
                candidate = $Final
                candidate_bytes = (Get-Item -LiteralPath $Final).Length
                candidate_sha256 = $Hash
                accepted_library_sha256 = $ExpectedAcceptedSha256
                quantization_contract_sha256 = $ExpectedContractSha256
                quantized_model_sha256 = $PinnedModelSha256
                feature_abi = if ($NnueU3) { 'thai-makhos-pair-921-v3' } else { 'thai-makhos-shared-137-v1' }
                evaluator = 'incremental AVX2 NNUE at non-terminal native search leaves'
                playing_path_changed = $true
                promotion_status = 'UNTESTED'
            }
        }
    }
    'cpuid' {
        $Src = (Resolve-Path -LiteralPath (Join-Path $ProjectRoot 'native\makhos_cpuid.c')).Path
        $Flags = @('-O2', '-march=x86-64', '-std=c17', '-Wall', '-Wextra', '-Werror', '-shared', '-Wl,/Brepro', '-Wl,/OPT:REF,/OPT:ICF')
        Invoke-NnueReproducibleBuild -VariantName 'cpuid' -DefaultDir 'build\cpuid' -FileName 'makhos_cpuid.dll' -Format 'thai-makhos-cpuid-build-v1' -SourcePath $Src -Flags $Flags -SkipArtifactPrereqs -SkipSearchManifestMetadata -BuildPayload {
            param($Final, $Hash)
            [ordered]@{
                format = 'thai-makhos-cpuid-build-v1'
                verdict = 'PASS'
                source = $Src
                source_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $Src).Hash
                compiler = $ClangCompiler
                compiler_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $ClangCompiler).Hash
                compiler_version = (@(& $ClangCompiler --version)[0]).Trim()
                flags = $Flags
                isa_tier = 'x86-64'
                reproducible_builds = 2
                byte_identical = $true
                cpuid_library = $Final
                cpuid_library_bytes = (Get-Item -LiteralPath $Final).Length
                cpuid_library_sha256 = $Hash
            }
        }
    }
    'endgame_c1' {
        Invoke-EndgameBuild -Subdir 'native_endgame_c1' -DllName 'makhos_endgame_tb.dll' -Sources @('native/makhos_endgame_tb.c')
    }
    'endgame_c2' {
        Invoke-EndgameBuild -Subdir 'native_endgame_c2' -DllName 'makhos_endgame_search.dll' -Sources @('native/makhos_endgame_search.c', 'native/makhos_endgame_tb.c')
    }
    'endgame_c3' {
        Invoke-EndgameBuild -Subdir 'native_endgame_c3' -DllName 'makhos_endgame_search_nnue.dll' -Sources @('native/makhos_endgame_search_nnue.c', 'native/makhos_endgame_tb.c')
    }
    'endgame_c4' {
        # -ModelV2b or -ModelPin pins that model in the endgame search too (B4 candidate side).
        $C4Defines = @()
        if ($ModelV2b) { $C4Defines += '-DMAKHOS_NNUE_MODEL_V2B=1' }
        if ($ModelPin) { $C4Defines += '-include'; $C4Defines += $ModelPin }
        if ($TbWinBand) { $C4Defines += '-DMAKHOS_EG_TB_BAND=1' }
        if ($FeatureWidth) { $C4Defines += "-DMAKHOS_NNUE_FEATURE_WIDTH=$FeatureWidth" }
        if ($NnueU2) { $C4Defines += '-DMAKHOS_NNUE_U2=1' }
        if ($NnueU3) { $C4Defines += '-DMAKHOS_NNUE_U3=1' }
        if ($NnueBuckets -gt 0) { $C4Defines += "-DMAKHOS_NNUE_BUCKETS=$NnueBuckets" }
        if ($SpeedPackV3 -or $IsaTier -ne 'baseline' -or $PgoGenerate -or $PgoUse -or $Lto -or $AlignFunctions) {
            $TierSpec = Get-IsaTierSpec -Tier $IsaTier
            $SrcMain = (Resolve-Path -LiteralPath (Join-Path $ProjectRoot 'native\makhos_endgame_search_nnue.c')).Path
            $SrcTb = (Resolve-Path -LiteralPath (Join-Path $ProjectRoot 'native\makhos_endgame_tb.c')).Path
            $C4Flags = @('-O3') + $TierSpec.ArchFlags + @(
                '-std=c17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-shared',
                '-fuse-ld=lld', '-flto=thin', '-fno-math-errno',
                '-Wl,/Brepro', '-Wl,/OPT:REF,/OPT:ICF',
                '-mllvm', '-align-all-functions=5',
                '-DMAKHOS_NNUE_FAST_AVX2=1',
                '-DMAKHOS_NNUE_SPARSE_L1=1'
            )
            if ($SpeedPackV3) { $C4Flags += '-DMAKHOS_SPEEDPACK_V3=1' }
            if ($SpeedPackV3B) { $C4Flags += '-DMAKHOS_SPEEDPACK_V3B=1' }
            if ($PgoGenerate) {
                if ($PgoProfileDir) {
                    $C4Flags += "-fprofile-generate=$PgoProfileDir"
                } else {
                    $C4Flags += '-fprofile-generate'
                }
            }
            if ($PgoUse) {
                $C4Flags += "-fprofile-use=$PgoUse"
                $C4Flags += '-Wno-profile-instr-unprofiled'
                $C4Flags += '-Wno-profile-instr-out-of-date'
                $C4Flags += '-Wno-backend-plugin'
            }
            $C4Flags += $C4Defines
            Invoke-NnueReproducibleBuild -VariantName 'endgame_c4' -DefaultDir 'build\native_endgame_c4_candidate' -FileName 'makhos_endgame_search_nnue.dll' -Format 'thai-makhos-endgame-c4-build-v2' -SourcePath $SrcMain -ExtraSources @($SrcTb) -Flags $C4Flags -SkipArtifactPrereqs -SkipSearchManifestMetadata -BuildPayload {
                param($Final, $Hash)
                $C4Payload = [ordered]@{
                    format = 'thai-makhos-endgame-c4-build-v2'
                    verdict = 'PASS'
                    source = $SrcMain
                    source_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $SrcMain).Hash
                    tb_source = $SrcTb
                    tb_source_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $SrcTb).Hash
                    compiler = $ClangCompiler
                    compiler_sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $ClangCompiler).Hash
                    compiler_version = (@(& $ClangCompiler --version)[0]).Trim()
                    flags = $C4Flags
                    isa_tier = $IsaTier
                    vector_target = $TierSpec.VectorTarget
                    lto = 'thin'
                    speed_pack_v3 = [bool]$SpeedPackV3
                    speed_pack_v3b = [bool]$SpeedPackV3B
                    reproducible_builds = 2
                    byte_identical = $true
                    endgame_library = $Final
                    endgame_library_bytes = (Get-Item -LiteralPath $Final).Length
                    endgame_library_sha256 = $Hash
                    quantized_model_sha256 = $PinnedModelSha256
                }
                if ($ModelPin) {
                    $C4Payload['model_pin'] = $ModelPin
                    $C4Payload['model_pin_sha256'] = (Get-FileHash -Algorithm SHA256 -LiteralPath $ModelPin).Hash
                }
                if ($PgoGenerate) { $C4Payload['pgo_mode'] = 'generate' }
                if ($PgoUse) {
                    $C4Payload['pgo_mode'] = 'use'
                    $C4Payload['pgo_profile'] = $PgoUse
                    $C4Payload['pgo_profile_sha256'] = (Get-FileHash -Algorithm SHA256 -LiteralPath $PgoUse).Hash
                }
                return $C4Payload
            }
        } else {
            Invoke-EndgameBuild -Subdir 'native_endgame_c4' -DllName 'makhos_endgame_search_nnue.dll' -Sources @('native/makhos_endgame_search_nnue.c', 'native/makhos_endgame_tb.c') -Define $C4Defines
        }
    }
    default {
        throw "Unknown variant: $Variant"
    }
}

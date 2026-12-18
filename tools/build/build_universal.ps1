<#
.SYNOPSIS
    Build the Freed Universal Multi-ISA release bundle (6 ISA tiers + CPUID helper + C4 endgame).
.DESCRIPTION
    Orchestrates reproducible byte-identical (repro_a == repro_b) builds across all
    universal x86-64 ISA tiers using tools/build/build_orchestrator.ps1 and writes
    universal_manifest.json with exact SHA-256 digests ready for gui_release manifests.
#>
param(
    [Parameter(Mandatory=$false)]
    [string]$OutputDirectory = 'build\universal',

    [Parameter(Mandatory=$false)]
    [string]$ModelPin,

    [Parameter(Mandatory=$false)]
    [switch]$ModelV2b,

    [Parameter(Mandatory=$false)]
    [string]$Model,

    [Parameter(Mandatory=$false)]
    [string]$TuneFile,

    [Parameter(Mandatory=$false)]
    [string]$PgoUse,

    [Parameter(Mandatory=$false)]
    [string[]]$Tiers = @('x86-64', 'sse41-popcnt', 'avx2', 'bmi2', 'avxvnni', 'avx512vnni'),

    [Parameter(Mandatory=$false)]
    [switch]$IncludeZnver3,

    [Parameter(Mandatory=$false)]
    [switch]$SkipEndgame,

    [Parameter(Mandatory=$false)]
    [switch]$Lto,

    [Parameter(Mandatory=$false)]
    [switch]$NoSpeedPackV3,

    [Parameter(Mandatory=$false)]
    [switch]$SpeedPackV3B,

    [Parameter(Mandatory=$false)]
    [switch]$PersistentSmpPool,

    [Parameter(Mandatory=$false)]
    [int]$NnueBuckets = 2,

    [Parameter(Mandatory=$false)]
    [int]$FeatureWidth = 256,

    [Parameter(Mandatory=$false)]
    [int]$HiddenWidth = 32
)

$ErrorActionPreference = 'Stop'

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$ProjectRoot = (Resolve-Path -LiteralPath (Join-Path $ScriptDir '..\..')).Path
$Orchestrator = Join-Path $ScriptDir 'build_orchestrator.ps1'

if ([IO.Path]::IsPathRooted($OutputDirectory)) {
    $OutDir = [IO.Path]::GetFullPath($OutputDirectory)
} else {
    $OutDir = [IO.Path]::GetFullPath((Join-Path $ProjectRoot $OutputDirectory))
}

function ConvertTo-ProjectRelPath {
    param([string]$AbsolutePath)
    $rootPrefix = $ProjectRoot.TrimEnd('\', '/') + [IO.Path]::DirectorySeparatorChar
    $full = [IO.Path]::GetFullPath($AbsolutePath)
    if ($full.StartsWith($rootPrefix, [StringComparison]::OrdinalIgnoreCase)) {
        return $full.Substring($rootPrefix.Length).Replace('\', '/')
    }
    return $full.Replace('\', '/')
}

$EffectiveTiers = @($Tiers)
if ($IncludeZnver3 -and ($EffectiveTiers -notcontains 'znver3')) {
    $EffectiveTiers += 'znver3'
}

if ($SpeedPackV3B -and $NoSpeedPackV3) {
    throw 'Cannot combine -SpeedPackV3B with -NoSpeedPackV3.'
}
if ($TuneFile) {
    $TuneFile = (Resolve-Path -LiteralPath $TuneFile).Path
}
if ($PgoUse) {
    $PgoUse = (Resolve-Path -LiteralPath $PgoUse).Path
}
if ($ModelPin) {
    $ModelPin = (Resolve-Path -LiteralPath $ModelPin).Path
}
if ($Model) {
    $Model = (Resolve-Path -LiteralPath $Model).Path
}

$CommonSearchFlags = @{
    StrictSearchKey     = $true
    TablebaseDrawCutoff = $true
    TablebaseWdl        = $true
    TablebaseClockless  = $true
    NullEvalGuard       = $true
    LogLmr              = $true
    HistoryMalus        = $true
    Singular            = $true
    NullVerify          = $true
    TtClocklessKey      = $true
    TtCluster16         = $true
    NnueFastAvx2        = $true
    NnueU2              = $true
    NnueU3              = $true
    NnueBuckets         = $NnueBuckets
    FeatureWidth        = $FeatureWidth
    HiddenWidth         = $HiddenWidth
    LazySmp             = $true
    Tunable             = $true
    SmartTime           = $true
    SmartTimeV2         = $true
    SmpFrontierVote     = $true
    SmpNmpTaintVerify   = $true
    SpeedPackV2         = $true
}
if (-not $NoSpeedPackV3) { $CommonSearchFlags['SpeedPackV3'] = $true }
if ($SpeedPackV3B) { $CommonSearchFlags['SpeedPackV3B'] = $true }
if ($PersistentSmpPool) { $CommonSearchFlags['PersistentSmpPool'] = $true }
if ($Lto) { $CommonSearchFlags['Lto'] = $true }
if ($PgoUse) { $CommonSearchFlags['PgoUse'] = $PgoUse }
if ($ModelPin) { $CommonSearchFlags['ModelPin'] = $ModelPin }
if ($ModelV2b) { $CommonSearchFlags['ModelV2b'] = $true }
if (-not (Test-Path -LiteralPath (Join-Path $ProjectRoot 'build\makhos_native_accepted.dll') -PathType Leaf)) {
    $CommonSearchFlags['SkipV1Prereqs'] = $true
}

$CommonC4Flags = @{
    NnueU2       = $true
    NnueU3       = $true
    NnueBuckets  = $NnueBuckets
    FeatureWidth = $FeatureWidth
    HiddenWidth  = $HiddenWidth
    TbWinBand    = $true
}
if (-not $NoSpeedPackV3) { $CommonC4Flags['SpeedPackV3'] = $true }
if ($SpeedPackV3B) { $CommonC4Flags['SpeedPackV3B'] = $true }
if ($PgoUse) { $CommonC4Flags['PgoUse'] = $PgoUse }
if ($ModelPin) { $CommonC4Flags['ModelPin'] = $ModelPin }
if ($ModelV2b) { $CommonC4Flags['ModelV2b'] = $true }

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

# 1. Build baseline x86-64 CPUID helper DLL.
$CpuidDir = Join-Path $OutDir 'cpuid'
Write-Host "[universal] Building cpuid helper -> $CpuidDir"
& $Orchestrator -Variant cpuid -OutputDirectory $CpuidDir | Out-Null
if (-not $?) { throw 'cpuid helper build failed' }
$CpuidDll = Join-Path $CpuidDir 'makhos_cpuid.dll'
$CpuidSha = (Get-FileHash -Algorithm SHA256 -LiteralPath $CpuidDll).Hash

# 2. Optional model copy.
$ModelEntry = $null
if ($Model) {
    $ModelDir = Join-Path $OutDir 'model'
    New-Item -ItemType Directory -Force -Path $ModelDir | Out-Null
    $ModelDst = Join-Path $ModelDir 'model.mknnue'
    Copy-Item -LiteralPath $Model -Destination $ModelDst -Force
    $ModelEntry = [ordered]@{
        path   = ConvertTo-ProjectRelPath $ModelDst
        sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $ModelDst).Hash
        bytes  = (Get-Item -LiteralPath $ModelDst).Length
    }
}

# 3. Build search & endgame_c4 DLLs for each requested ISA tier.
$SearchVariants = [ordered]@{}
$EndgameVariants = [ordered]@{}
$PinnedModelSha = $null
$CompilerVersion = $null

foreach ($Tier in $EffectiveTiers) {
    $TierSearchDir = Join-Path $OutDir ("search\$Tier")
    Write-Host "[universal] Building search tier '$Tier' -> $TierSearchDir"
    $SearchJson = & $Orchestrator -Variant nnue_search_candidate -OutputDirectory $TierSearchDir -IsaTier $Tier @CommonSearchFlags
    if (-not $?) { throw "Search tier '$Tier' build failed" }
    $SearchManifest = ($SearchJson -join "`n") | ConvertFrom-Json
    if (-not $PinnedModelSha) { $PinnedModelSha = $SearchManifest.quantized_model_sha256 }
    if (-not $CompilerVersion) { $CompilerVersion = $SearchManifest.compiler_version }

    $SearchDll = Join-Path $TierSearchDir 'makhos_native_nnue_candidate_v1.dll'
    if ($SpeedPackV3B -and $NoSpeedPackV3) {
    throw 'Cannot combine -SpeedPackV3B with -NoSpeedPackV3.'
}
if ($TuneFile) {
        Copy-Item -LiteralPath $TuneFile -Destination ($SearchDll + '.tune') -Force
    }
    $SearchVariants[$Tier] = [ordered]@{
        path   = ConvertTo-ProjectRelPath $SearchDll
        sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $SearchDll).Hash
        bytes  = (Get-Item -LiteralPath $SearchDll).Length
    }

    if (-not $SkipEndgame) {
        $TierC4Dir = Join-Path $OutDir ("endgame_c4\$Tier")
        Write-Host "[universal] Building endgame_c4 tier '$Tier' -> $TierC4Dir"
        & $Orchestrator -Variant endgame_c4 -OutputDirectory $TierC4Dir -IsaTier $Tier @CommonC4Flags | Out-Null
        if (-not $?) { throw "endgame_c4 tier '$Tier' build failed" }
        $C4Dll = Join-Path $TierC4Dir 'makhos_endgame_search_nnue.dll'
        $EndgameVariants[$Tier] = [ordered]@{
            path   = ConvertTo-ProjectRelPath $C4Dll
            sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $C4Dll).Hash
            bytes  = (Get-Item -LiteralPath $C4Dll).Length
        }
    }
}

$Commit = $null
$Dirty = $null
$TopLevel = & git -C $ProjectRoot rev-parse --show-toplevel 2>$null
if ($LASTEXITCODE -eq 0 -and $TopLevel -and [IO.Path]::GetFullPath($TopLevel.Trim()).Equals($ProjectRoot, [StringComparison]::OrdinalIgnoreCase)) {
    $Commit = (& git -C $ProjectRoot rev-parse HEAD).Trim()
    $Dirty = [bool](& git -C $ProjectRoot status --porcelain -- native tools/build)
}

$UniversalManifest = [ordered]@{
    format                          = 'thai-makhos-universal-build-v1'
    source_commit                   = $Commit
    source_dirty                    = $Dirty
    compiler_version                = $CompilerVersion
    speed_pack_v3                   = (-not $NoSpeedPackV3)
    speed_pack_v3b                  = [bool]$SpeedPackV3B
    persistent_smp_pool             = [bool]$PersistentSmpPool
    tiers                           = $EffectiveTiers
    quantized_model_sha256          = $PinnedModelSha
    cpuid_helper                    = [ordered]@{
        path   = ConvertTo-ProjectRelPath $CpuidDll
        sha256 = $CpuidSha
        bytes  = (Get-Item -LiteralPath $CpuidDll).Length
    }
    native_library_variants         = $SearchVariants
    native_endgame_library_variants = $EndgameVariants
}
if ($ModelEntry) {
    $UniversalManifest['nnue_model'] = $ModelEntry
}
if ($PgoUse) {
    $UniversalManifest['pgo_profile'] = $PgoUse
    $UniversalManifest['pgo_profile_sha256'] = (Get-FileHash -Algorithm SHA256 -LiteralPath $PgoUse).Hash
}

$ManifestPath = Join-Path $OutDir 'universal_manifest.json'
$Encoded = ($UniversalManifest | ConvertTo-Json -Depth 6) + "`n"
[IO.File]::WriteAllText($ManifestPath, $Encoded, [Text.UTF8Encoding]::new($false))
Write-Host "[universal] Wrote $ManifestPath"
$Encoded

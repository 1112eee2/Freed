<#
.SYNOPSIS
    Build Freed V3.0.0 standalone pure-C17 Multi-ISA Windows executable (`freed.exe`).

.DESCRIPTION
    Compiles all 6 x86-64 ISA tiers (x86-64, sse41-popcnt, avx2, bmi2, avxvnni,
    avx512vnni) from `native/freed_tier_tu.c` using the single-source champion
    configuration in `native/freed_config.h`, and links them statically into one
    portable `freed.exe` (KERNEL32.dll only, zero Python dependency).

    Supports optional ThinLTO (`-Lto`) and Profile-Guided Optimization (`-Pgo`,
    training a dedicated per-tier profile on host-supported tiers with an NNUE
    model so tier profiles never mix).
#>
param(
    [string]$OutputDir = "build\standalone",
    [string]$Cc = "clang",
    [string]$Profdata = "llvm-profdata",
    [switch]$HceOnly,
    [switch]$Lto,
    [switch]$Pgo,
    [string]$PgoModel = "",
    [int]$PgoDepth = 16,
    [string]$ModelPin = "",
    [string[]]$ExtraDefines = @()
)

$ErrorActionPreference = "Stop"
if ($Cc -eq "clang" -and -not (Get-Command clang -ErrorAction SilentlyContinue)) {
    $llvmClang = "C:\Program Files\LLVM\bin\clang.exe"
    if (Test-Path $llvmClang) { $Cc = $llvmClang }
}
if ($Profdata -eq "llvm-profdata" -and -not (Get-Command llvm-profdata -ErrorAction SilentlyContinue)) {
    $llvmProf = "C:\Program Files\LLVM\bin\llvm-profdata.exe"
    if (Test-Path $llvmProf) { $Profdata = $llvmProf }
}
$RepoRoot = (Resolve-Path $PSScriptRoot).Path
$OutAbs = if ([System.IO.Path]::IsPathRooted($OutputDir)) { $OutputDir } else { Join-Path $RepoRoot $OutputDir }
$ObjDir = Join-Path $OutAbs "objs"
New-Item -ItemType Directory -Force -Path $ObjDir | Out-Null

$Tiers = @(
    @{ Name = "x86-64";       Sym = "freed_tier_ops_x86_64";       Id = 0; Arch = @("-march=x86-64", "-DMAKHOS_NNUE_ALLOW_NON_AVX2=1", "-DMAKHOS_USE_PEXT=0") },
    @{ Name = "sse41-popcnt"; Sym = "freed_tier_ops_sse41_popcnt"; Id = 1; Arch = @("-march=x86-64-v2", "-DMAKHOS_NNUE_ALLOW_NON_AVX2=1", "-DMAKHOS_USE_PEXT=0") },
    @{ Name = "avx2";         Sym = "freed_tier_ops_avx2";         Id = 2; Arch = @("-march=x86-64", "-mavx2", "-mfma", "-mpopcnt", "-mbmi", "-mlzcnt", "-mmovbe", "-DMAKHOS_USE_PEXT=0") },
    @{ Name = "bmi2";         Sym = "freed_tier_ops_bmi2";         Id = 3; Arch = @("-march=x86-64-v3", "-DMAKHOS_USE_PEXT=1") },
    @{ Name = "avxvnni";      Sym = "freed_tier_ops_avxvnni";      Id = 4; Arch = @("-march=x86-64-v3", "-mavxvnni", "-DMAKHOS_USE_PEXT=1") },
    @{ Name = "avx512vnni";   Sym = "freed_tier_ops_avx512vnni";   Id = 5; Arch = @("-march=x86-64-v4", "-mavx512vnni", "-DMAKHOS_USE_PEXT=1") }
)

$CommonCFlags = @(
    "-O3", "-fno-math-errno", "-std=c17",
    "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
    "-I$RepoRoot\native"
)
if ($Cc -match "clang") {
    $CommonCFlags += @("-mllvm", "-align-all-functions=5")
}
if ($HceOnly) {
    $CommonCFlags += "-DMAKHOS_NNUE_SEARCH_CANDIDATE=0"
} else {
    $CommonCFlags += "-DMAKHOS_NNUE_SEARCH_CANDIDATE=1"
}
if ($ModelPin) {
    $CommonCFlags += @("-include", $ModelPin)
}
foreach ($d in $ExtraDefines) {
    if ($d) { $CommonCFlags += "-D$d" }
}

$HostFlags = @(
    "-O3", "-march=x86-64", "-fno-math-errno", "-std=c17",
    "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
    "-I$RepoRoot\native",
    "-DFREED_HAS_TIER_X86_64=1", "-DFREED_HAS_TIER_SSE41_POPCNT=1",
    "-DFREED_HAS_TIER_AVX2=1", "-DFREED_HAS_TIER_BMI2=1",
    "-DFREED_HAS_TIER_AVXVNNI=1", "-DFREED_HAS_TIER_AVX512VNNI=1"
)
foreach ($d in $ExtraDefines) {
    if ($d) { $HostFlags += "-D$d" }
}

$LinkFlags = @()
if ($Lto) {
    $LinkFlags += @("-flto=thin", "-fuse-ld=lld")
}

function Invoke-Checked {
    param([string]$Exe, [string[]]$ArgList)
    & $Exe @ArgList
    if ($LASTEXITCODE -ne 0) {
        throw "Command failed ($LASTEXITCODE): $Exe $($ArgList -join ' ')"
    }
}

# Build host glue objects once (always baseline x86-64, zero SIMD instructions)
$HostSrcs = @("freed_inflate", "freed_book", "freed_uci", "freed_main")
$HostObjs = @()
foreach ($src in $HostSrcs) {
    $obj = Join-Path $ObjDir "$src.o"
    $args = @($HostFlags)
    if ($Lto) { $args += "-flto=thin" }
    $args += @("-c", (Join-Path $RepoRoot "native\$src.c"), "-o", $obj)
    Invoke-Checked $Cc $args
    $HostObjs += $obj
}

$PgoProfiles = @{}
if ($Pgo) {
    if (-not $HceOnly -and (-not $PgoModel -or -not (Test-Path -LiteralPath $PgoModel))) {
        throw "PGO NNUE build requires -PgoModel pointing to model.mknnue"
    }
    $PgoDir = Join-Path $OutAbs "pgo_tmp"
    if (Test-Path $PgoDir) { Remove-Item -Recurse -Force $PgoDir }
    New-Item -ItemType Directory -Force -Path $PgoDir | Out-Null

    # Build instrumented probe binary with all 6 tiers, train ONLY supported tiers in isolated profdata
    $PgoHostObjs = @()
    foreach ($src in $HostSrcs) {
        $obj = Join-Path $PgoDir "$src.o"
        Invoke-Checked $Cc (@($HostFlags) + @("-c", (Join-Path $RepoRoot "native\$src.c"), "-o", $obj))
        $PgoHostObjs += $obj
    }

    foreach ($t in $Tiers) {
        $tierPgoDir = Join-Path $PgoDir $t.Name
        New-Item -ItemType Directory -Force -Path $tierPgoDir | Out-Null
        $instObj = Join-Path $tierPgoDir "tier.o"
        $instExe = Join-Path $tierPgoDir "freed_pgo_gen.exe"
        $tArgs = @($CommonCFlags) + @($t.Arch) + @(
            "-DMAKHOS_ISA_TIER=$($t.Id)",
            "-DFREED_TIER_ID=$($t.Id)",
            "-DFREED_TIER_NAME=$($t.Name)",
            "-DFREED_TIER_ENTRY=$($t.Sym)",
            "-fprofile-generate=$tierPgoDir",
            "-mllvm", "-vp-counters-per-site=6",
            "-c", (Join-Path $RepoRoot "native\freed_tier_tu.c"), "-o", $instObj
        )
        Invoke-Checked $Cc $tArgs
        $tierDefine = "-DFREED_HAS_TIER_" + ($t.Name.ToUpperInvariant() -replace '-', '_') + "=1"
        $singleMain = Join-Path $tierPgoDir "freed_main.o"
        Invoke-Checked $Cc @(
            "-O3", "-march=x86-64", "-std=c17", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
            "-I$RepoRoot\native", $tierDefine,
            "-c", (Join-Path $RepoRoot "native\freed_main.c"), "-o", $singleMain
        )
        $singleHost = @($PgoHostObjs[0..2]) + @($singleMain)
        Invoke-Checked $Cc (@($instObj) + $singleHost + @("-fprofile-generate=$tierPgoDir", "-o", $instExe))

        # Probe whether this host CPU supports the tier (clean exit code 2 if unsupported)
        $prevEap = $ErrorActionPreference
        $ErrorActionPreference = "Continue"
        $null = & $instExe --isa $t.Name --version 2>&1
        $probeRc = $LASTEXITCODE
        $ErrorActionPreference = $prevEap
        if ($probeRc -eq 0) {
            Write-Host "[PGO] Training tier $($t.Name) (bench $PgoDepth)..."
            $env:LLVM_PROFILE_FILE = Join-Path $tierPgoDir "freed_%p.profraw"
            $benchArgs = @("--isa", $t.Name)
            if (-not $HceOnly) { $benchArgs += @("--nnue-model", $PgoModel) }
            $benchArgs += @("bench", "$PgoDepth")
            Invoke-Checked $instExe $benchArgs
            Remove-Item Env:\LLVM_PROFILE_FILE -ErrorAction SilentlyContinue
            $raws = Get-ChildItem -Path $tierPgoDir -Filter "*.profraw" | ForEach-Object { $_.FullName }
            if ($raws.Count -gt 0) {
                $merged = Join-Path $tierPgoDir "merged.profdata"
                Invoke-Checked $Profdata (@("merge", "-output=$merged") + $raws)
                $PgoProfiles[$t.Name] = $merged
            }
        } else {
            Write-Host "[PGO] Skipping unsupported host tier $($t.Name) (will use bmi2/avx2 fallback profile if available)"
        }
    }
}

$TierObjs = @()
foreach ($t in $Tiers) {
    $obj = Join-Path $ObjDir "tier_$($t.Name).o"
    $tArgs = @($CommonCFlags) + @($t.Arch) + @(
        "-DMAKHOS_ISA_TIER=$($t.Id)",
        "-DFREED_TIER_ID=$($t.Id)",
        "-DFREED_TIER_NAME=$($t.Name)",
        "-DFREED_TIER_ENTRY=$($t.Sym)"
    )
    if ($Lto) { $tArgs += "-flto=thin" }
    $profFile = $null
    $isFallbackProf = $false
    if ($PgoProfiles.ContainsKey($t.Name)) {
        $profFile = $PgoProfiles[$t.Name]
    } elseif ($Pgo -and $PgoProfiles.ContainsKey("bmi2")) {
        $profFile = $PgoProfiles["bmi2"]
        $isFallbackProf = $true
    }
    if ($profFile) {
        $tArgs += @("-fprofile-use=$profFile", "-Wno-profile-instr-unprofiled", "-Wno-profile-instr-out-of-date")
        if ($isFallbackProf) { $tArgs += "-Wno-backend-plugin" }
    }
    $tArgs += @("-c", (Join-Path $RepoRoot "native\freed_tier_tu.c"), "-o", $obj)
    Invoke-Checked $Cc $tArgs
    $TierObjs += $obj
}

$OutExe = Join-Path $OutAbs "freed.exe"
Invoke-Checked $Cc ($TierObjs + $HostObjs + $LinkFlags + @("-o", $OutExe))

if ($Pgo) {
    $PgoDir = Join-Path $OutAbs "pgo_tmp"
    if (Test-Path $PgoDir) { Remove-Item -Recurse -Force $PgoDir }
}

$ExeSha = (Get-FileHash -Algorithm SHA256 -Path $OutExe).Hash.ToUpperInvariant()
Write-Host "BUILT: $OutExe (SHA256=$ExeSha)"
& $OutExe --version
if ($LASTEXITCODE -ne 0) { throw "freed.exe --version failed" }

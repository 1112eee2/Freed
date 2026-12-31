<#
.SYNOPSIS
    Build Freed V3.1.0 standalone pure-C17 Multi-ISA Windows executable (`freed.exe`).

.DESCRIPTION
    Compiles six x86-64 or two ARM64 ISA tiers from native/freed_tier_tu.c
    using the shared champion configuration in `native/freed_config.h`, and links them statically into one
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
    [switch]$PgoSmp,
    [string]$PgoTbDir = "",
    [string]$ModelPin = "",
    [string[]]$ExtraDefines = @(),
    [string]$EmbedModel = "",
    [ValidateSet("auto", "x64", "arm64")][string]$Arch = "auto"
)

$ErrorActionPreference = "Stop"
if ($EmbedModel) {
    if ($HceOnly) { throw "-EmbedModel requires NNUE; remove -HceOnly" }
    $net = Get-Item -LiteralPath $EmbedModel
    if ($net.PSIsContainer -or -not $net.Length) { throw "Empty or invalid -EmbedModel" }
    $EmbedModel = $net.FullName.Replace('\', '/')
}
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

if ($Arch -eq "auto") {
    $Arch = [System.Runtime.InteropServices.RuntimeInformation]::OSArchitecture.ToString().ToLowerInvariant()
}
if ($Arch -eq "arm64") {
    $Target = "--target=aarch64-pc-windows-msvc"
    $HostMarch = "-march=armv8-a"
    $FallbackTier = "arm64-neon"
    $Tiers = @(
        @{ Name = "arm64-neon"; Sym = "freed_tier_ops_arm64_neon"; Id = 10; Arch = @("-march=armv8-a", "-DMAKHOS_NNUE_ALLOW_NON_AVX2=1", "-DMAKHOS_USE_PEXT=0") },
        @{ Name = "arm64-dotprod"; Sym = "freed_tier_ops_arm64_dotprod"; Id = 11; Arch = @("-march=armv8.2-a+dotprod", "-DMAKHOS_NNUE_ALLOW_NON_AVX2=1", "-DMAKHOS_USE_PEXT=0") }
    )
    if ($Pgo) {
        $resource = & $Cc $Target -print-resource-dir
        if ($LASTEXITCODE -ne 0) { throw "Cannot locate Clang resource directory for $Target" }
        $runtime = Join-Path $resource "lib\windows\clang_rt.profile-aarch64.lib"
        if (-not (Test-Path -LiteralPath $runtime -PathType Leaf)) {
            throw "ARM64 -Pgo requires $runtime. Install the runtime or explicitly omit -Pgo."
        }
    }
} elseif ($Arch -eq "x64") {
    $Target = "--target=x86_64-pc-windows-msvc"
    $HostMarch = "-march=x86-64"
    $FallbackTier = "bmi2"
    $Tiers = @(
        @{ Name = "x86-64";       Sym = "freed_tier_ops_x86_64";       Id = 0; Arch = @("-march=x86-64", "-DMAKHOS_NNUE_ALLOW_NON_AVX2=1", "-DMAKHOS_USE_PEXT=0") },
        @{ Name = "sse41-popcnt"; Sym = "freed_tier_ops_sse41_popcnt"; Id = 1; Arch = @("-march=x86-64-v2", "-DMAKHOS_NNUE_ALLOW_NON_AVX2=1", "-DMAKHOS_USE_PEXT=0") },
        @{ Name = "avx2";         Sym = "freed_tier_ops_avx2";         Id = 2; Arch = @("-march=x86-64", "-mavx2", "-mfma", "-mpopcnt", "-mbmi", "-mlzcnt", "-mmovbe", "-DMAKHOS_USE_PEXT=0") },
        @{ Name = "bmi2";         Sym = "freed_tier_ops_bmi2";         Id = 3; Arch = @("-march=x86-64-v3", "-DMAKHOS_USE_PEXT=1") },
        @{ Name = "avxvnni";      Sym = "freed_tier_ops_avxvnni";      Id = 4; Arch = @("-march=x86-64-v3", "-mavxvnni", "-DMAKHOS_USE_PEXT=1") },
        @{ Name = "avx512vnni";   Sym = "freed_tier_ops_avx512vnni";   Id = 5; Arch = @("-march=x86-64-v4", "-mavx512vnni", "-DMAKHOS_USE_PEXT=1") }
    )
} else {
    throw "Unsupported Windows architecture: $Arch"
}
Write-Host "Building $Arch ($Target), $($Tiers.Count) tiers; PGO=$([bool]$Pgo)"

$CommonCFlags = @(
    $Target, "-O3", "-fno-math-errno", "-std=c17",
    "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
    "-I$RepoRoot\native"
)
if ($Arch -eq "x64" -and $Cc -match "clang") {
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

$BaseHostFlags = @(
    $Target, "-O3", $HostMarch, "-fno-math-errno", "-std=c17",
    "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
    "-I$RepoRoot\native"
)
foreach ($d in $ExtraDefines) {
    if ($d) { $BaseHostFlags += "-D$d" }
}
$HostFlags = @($BaseHostFlags)
foreach ($t in $Tiers) {
    $t.Define = "-DFREED_HAS_TIER_" + ($t.Name.ToUpperInvariant() -replace '-', '_') + "=1"
    $HostFlags += $t.Define
}

$LinkFlags = @($Target)
if ($Lto -or $Arch -eq 'arm64') { $LinkFlags += "-fuse-ld=lld" }
$ProbeLinkFlags = @($LinkFlags)
if ($Lto) { $LinkFlags += "-flto=thin" }

function Invoke-Checked {
    param([string]$Exe, [string[]]$ArgList)
    & $Exe @ArgList
    if ($LASTEXITCODE -ne 0) {
        throw "Command failed ($LASTEXITCODE): $Exe $($ArgList -join ' ')"
    }
}

# Baseline host objects must execute before ISA selection.
$SharedHostSrcs = @("freed_inflate", "freed_book", "freed_uci")
$HostSrcs = $SharedHostSrcs + @("freed_main")
$HostObjs = @()
foreach ($src in $HostSrcs) {
    $obj = Join-Path $ObjDir "$src.o"
    $args = @($HostFlags)
    if ($Lto) { $args += "-flto=thin" }
    $args += @("-c", (Join-Path $RepoRoot "native\$src.c"), "-o", $obj)
    Invoke-Checked $Cc $args
    $HostObjs += $obj
}

# A generated include preserves literal quotes under both Windows PowerShell and pwsh.
# Compile the payload separately: no ThinLTO, no profile flags and no per-tier copies.
$NetObj = Join-Path $ObjDir "freed_embedded_net.o"
$NetFlags = @($HostFlags)
if ($EmbedModel) {
    $include = Join-Path $ObjDir "embed_path.h"
    [IO.File]::WriteAllText($include, ('#define FREED_EMBED_PATH "' + $EmbedModel + '"' + [Environment]::NewLine))
    $NetFlags += @("-include", $include)
}
Invoke-Checked $Cc ($NetFlags + @("-c", "$RepoRoot\native\freed_embedded_net.c", "-o", $NetObj))
$HostObjs += $NetObj

$PgoProfiles = @{}
if ($Pgo) {
    if (-not $HceOnly -and (-not $PgoModel -or -not (Test-Path -LiteralPath $PgoModel))) {
        throw "PGO NNUE build requires -PgoModel pointing to model.mknnue"
    }
    $PgoDir = Join-Path $OutAbs "pgo_tmp"
    if (Test-Path $PgoDir) { Remove-Item -Recurse -Force $PgoDir }
    New-Item -ItemType Directory -Force -Path $PgoDir | Out-Null

    # The shared probe glue uses the empty payload; each tier gets its own main and profile.
    $PgoHostObjs = @()
    foreach ($src in ($SharedHostSrcs + @("freed_embedded_net"))) {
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
        $singleMain = Join-Path $tierPgoDir "freed_main.o"
        Invoke-Checked $Cc ($BaseHostFlags + @($t.Define,
            "-c", (Join-Path $RepoRoot "native\freed_main.c"), "-o", $singleMain))
        $singleHost = $PgoHostObjs + @($singleMain)
        Invoke-Checked $Cc ($ProbeLinkFlags + @($instObj) + $singleHost + @("-fprofile-generate=$tierPgoDir", "-o", $instExe))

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
            if ($PgoSmp) {
                Write-Host "[PGO] Training tier $($t.Name) 12T SMP workload..."
                $smpScript = @("uci", "setoption name Rules value invincible2", "setoption name OwnBook value false", "setoption name Threads value 12", "setoption name Hash value 128")
                if ($PgoTbDir) { $smpScript += "setoption name ClocklessTbDir value $PgoTbDir" }
                $smpScript += @("isready", "position startpos moves 25-22 5-9 29-25 9-14 25-21 1-5 30-25 8-12", "go movetime 500", "ucinewgame", "isready", "position startpos moves 26-23 6-10 30-26 8-12 23-19 1-6 25-22", "go movetime 500", "ucinewgame", "isready", "position startpos moves 27-24 7-11 24-19 8-12 26-22 4-8", "go movetime 500", "ucinewgame", "isready", "quit")
                $uciArgs = @("--isa", $t.Name)
                if (-not $HceOnly) { $uciArgs += @("--nnue-model", $PgoModel) }
                $smpScript | & $instExe @uciArgs | Out-Null
                if ($LASTEXITCODE -ne 0) { throw "PGO 12T SMP workload failed ($LASTEXITCODE)" }
            }
            Remove-Item Env:\LLVM_PROFILE_FILE -ErrorAction SilentlyContinue
            $raws = Get-ChildItem -Path $tierPgoDir -Filter "*.profraw" | ForEach-Object { $_.FullName }
            if (-not $raws) { throw "No profile data for $($t.Name)" }
            $merged = Join-Path $tierPgoDir "merged.profdata"
            Invoke-Checked $Profdata (@("merge", "-output=$merged") + $raws)
            $PgoProfiles[$t.Name] = $merged
        } elseif ($probeRc -eq 2) {
            Write-Host "[PGO] Unsupported tier $($t.Name); fallback profile: $FallbackTier if available"
        } else {
            throw "PGO probe for $($t.Name) exited $probeRc"
        }
    }
    if (-not $PgoProfiles.Count) { throw "No supported PGO tier produced a profile" }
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
    } elseif ($Pgo -and $PgoProfiles.ContainsKey($FallbackTier)) {
        $profFile = $PgoProfiles[$FallbackTier]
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
Invoke-Checked $Cc ($LinkFlags + $TierObjs + $HostObjs + @("-o", $OutExe))

if ($Arch -eq "arm64") {
    # Check before executing: Windows ARM64 can run an accidentally emitted x64 PE.
    $pe = [IO.BinaryReader]::new([IO.File]::OpenRead($OutExe))
    try {
        if ($pe.ReadUInt16() -ne 0x5A4D) { throw "Invalid MZ header" }
        $pe.BaseStream.Position = 0x3C
        $pe.BaseStream.Position = $pe.ReadUInt32()
        if ($pe.ReadUInt32() -ne 0x4550) { throw "Invalid PE signature" }
        $machine = $pe.ReadUInt16()
        if ($machine -ne 0xAA64) { throw ("Expected ARM64 PE Machine 0xAA64, got 0x{0:X4}" -f $machine) }
        Write-Host "Verified ARM64 PE Machine 0xAA64"
    } finally {
        $pe.Dispose()
    }
}

if ($Pgo) {
    $PgoDir = Join-Path $OutAbs "pgo_tmp"
    if (Test-Path $PgoDir) { Remove-Item -Recurse -Force $PgoDir }
}

if ($EmbedModel) {
    $smoke = Join-Path $OutAbs ("embed-smoke-" + [guid]::NewGuid())
    New-Item -ItemType Directory -Path $smoke | Out-Null
    $copy = Join-Path $smoke "freed.exe"
    try {
        Copy-Item -LiteralPath $OutExe -Destination $copy
        Push-Location -LiteralPath $smoke
        try { Invoke-Checked $copy @("bench", "1") } finally { Pop-Location }
    } finally {
        if (Test-Path -LiteralPath $copy) { Remove-Item -LiteralPath $copy }
        Remove-Item -LiteralPath $smoke
    }
}

$ExeSha = (Get-FileHash -Algorithm SHA256 -Path $OutExe).Hash.ToUpperInvariant()
Write-Host "BUILT: $OutExe (SHA256=$ExeSha)"
& $OutExe --version
if ($LASTEXITCODE -ne 0) { throw "freed.exe --version failed" }

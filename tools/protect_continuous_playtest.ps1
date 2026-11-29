# Run Prepare before replacing runtime files. Pass its final digest to Check afterwards.
param(
    [Parameter(Mandatory)][ValidateSet('Prepare','Check')][string]$Phase,
    [Parameter(Mandatory)][string]$Verifier,
    [string]$ExpectedDigest
)
$ErrorActionPreference = 'Stop'
$stableRuntime = 'E:\RaidlineBuild\candidates\integrated-playtest'
$profiles = Join-Path $stableRuntime 'test-profiles'
$stable = Join-Path $profiles 'continuous'
$seed = 'E:\RaidlineBuild\candidates\held-weapon-scale-pilot-v1\test-profiles\held-weapon-scale-pilot-v1'

function Assert-PhysicalDirectory([string]$Directory) {
    $item = Get-Item -LiteralPath $Directory -Force
    if (!$item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Expected a physical directory: $Directory"
    }
}

function Get-SaveDigest([string]$Directory) {
    Assert-PhysicalDirectory $Directory
    $lines = foreach ($entry in (Get-ChildItem -LiteralPath $Directory -Recurse -Force | Sort-Object FullName)) {
        if ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint) {
            throw "Unexpected linked entry: $($entry.FullName)"
        }
        if (!$entry.PSIsContainer) {
            $hash = (Get-FileHash -LiteralPath $entry.FullName -Algorithm SHA256).Hash
            $relative = $entry.FullName.Substring($Directory.Length + 1)
            "$relative $hash"
        }
    }
    $sha = [Security.Cryptography.SHA256]::Create()
    try {
        [BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes(($lines -join "`n")))).Replace('-','')
    } finally {
        $sha.Dispose()
    }
}

function Test-ProductionReader([string]$Directory, [switch]$RequireBoth) {
    $options = @(if ($RequireBoth) { '--require-both' })
    & $Verifier $Directory @options | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "Production profile validation failed: $Directory" }
}

if (!(Test-Path -LiteralPath $Verifier -PathType Leaf)) { throw "Missing verifier: $Verifier" }
if ($Phase -eq 'Check' -and $ExpectedDigest -notmatch '^[a-f0-9]{64}$') {
    throw 'Check requires the digest returned by Prepare.'
}
if ((Get-Process -Name Project_Raidline -ErrorAction SilentlyContinue | Where-Object {
    $_.Path -eq (Join-Path $stableRuntime 'Project_Raidline.exe') -or
    $_.Path -eq 'E:\RaidlineBuild\candidates\held-weapon-scale-pilot-v1\Project_Raidline.exe'
})) { throw 'Close the active trial before taking a consistent save snapshot.' }
if ($Phase -eq 'Prepare' -and !(Test-Path -LiteralPath $stable)) {
    $sourceDigest = Get-SaveDigest $seed
    $identity = (Get-Content -Raw -LiteralPath (Join-Path $seed 'profile.json') | ConvertFrom-Json).profile_id
    if ($identity -ne 'held-weapon-scale-pilot-playtest') { throw "Unexpected seed profile: $identity" }
    Test-ProductionReader $seed -RequireBoth
    [IO.Directory]::CreateDirectory($stableRuntime) | Out-Null
    Assert-PhysicalDirectory $stableRuntime
    [IO.Directory]::CreateDirectory($profiles) | Out-Null
    Assert-PhysicalDirectory $profiles
    $stage = Join-Path $profiles ('continuous-stage-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $stage -ErrorAction Stop | Out-Null
    try {
        Get-ChildItem -LiteralPath $seed -Force | ForEach-Object {
            Copy-Item -LiteralPath $_.FullName -Destination $stage -Recurse
        }
        if ((Get-SaveDigest $stage) -ne $sourceDigest -or (Get-SaveDigest $seed) -ne $sourceDigest) {
            throw 'Seed or copied files changed during preparation.'
        }
        Test-ProductionReader $stage -RequireBoth
        # Directory.Move fails on an occupied destination, even if another publisher wins the race.
        [IO.Directory]::Move($stage, $stable)
    } finally {
        if (Test-Path -LiteralPath $stage) {
            $resolved = (Resolve-Path -LiteralPath $stage).Path
            if ((Split-Path -Parent $resolved) -ne $profiles -or
                (Split-Path -Leaf $resolved) -notmatch '^continuous-stage-[a-f0-9]{32}$') {
                throw "Unexpected stage path: $resolved"
            }
            Assert-PhysicalDirectory $resolved
            Remove-Item -LiteralPath $resolved -Recurse -Force
        }
    }
}
Assert-PhysicalDirectory $stableRuntime
Assert-PhysicalDirectory $profiles
$digest = Get-SaveDigest $stable
Test-ProductionReader $stable
if ((Get-SaveDigest $stable) -ne $digest -or ($Phase -eq 'Check' -and $digest -ne $ExpectedDigest)) {
    throw 'The continuous save changed. Preserve it and inspect before switching the desktop entry.'
}
$digest

param(
    [Parameter(Mandatory = $true)]
    [string]$Version,

    [string]$BaseTag = "",

    [switch]$ApplyVersion
)

$ErrorActionPreference = "Stop"

$CleanVer = $Version.Trim() -replace '^[vV]', ''
if ($CleanVer -notmatch '^(\d+)\.(\d+)\.(\d+)$') {
    Write-Error "Invalid version '$Version'. Expected format: vX.Y.Z or X.Y.Z (e.g., v1.0.0)."
    exit 1
}

$Major      = $Matches[1]
$Minor      = $Matches[2]
$Patch      = $Matches[3]
$SemVer     = "$Major.$Minor.$Patch"
$Tag        = "v$SemVer"
$CommaVer   = "$Major,$Minor,$Patch,0"
$DotFourVer = "$Major.$Minor.$Patch.0"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..\..\..")).Path

if ([string]::IsNullOrWhiteSpace($BaseTag)) {
    $tags = git -C $RepoRoot tag --list "v*" --sort=-creatordate 2>$null
    if ($LASTEXITCODE -eq 0 -and $tags) {
        foreach ($t in $tags) {
            $trimmed = $t.Trim()
            if ($trimmed -and $trimmed -ne $Tag) {
                $BaseTag = $trimmed
                break
            }
        }
    }
}

$script:PassCount = 0
$script:WarnCount = 0
$script:FailCount = 0

function Write-Pass { param([string]$Message) $script:PassCount++; Write-Host ("[PASS] {0}" -f $Message) -ForegroundColor Green }
function Write-Warn { param([string]$Message) $script:WarnCount++; Write-Host ("[WARN] {0}" -f $Message) -ForegroundColor Yellow }
function Write-Fail { param([string]$Message) $script:FailCount++; Write-Host ("[FAIL] {0}" -f $Message) -ForegroundColor Red }

function Write-Utf8NoBom {
    param([string]$Path, [string]$Text)
    $enc = New-Object System.Text.UTF8Encoding($false)
    [System.IO.File]::WriteAllText($Path, $Text, $enc)
}

Write-Host ("=== AwwwNet Release Preparation Audit ({0}) ===" -f $Tag) -ForegroundColor Cyan
Write-Host ("Base tag: {0}" -f ($(if ($BaseTag) { $BaseTag } else { "(none detected)" })))
Write-Host ""

$ManifestJsonRel = "SKSE\Plugins\SkyrimNet\external\tetherball88.awwwnet\manifest.json"
$ManifestYamlRel = "SKSE\Plugins\SkyrimNet\config\plugins\AwwwNet\manifest.yaml"
$ManifestJson    = Join-Path $RepoRoot $ManifestJsonRel
$ManifestYaml    = Join-Path $RepoRoot $ManifestYamlRel
$CMakePath       = Join-Path $RepoRoot "SKSE_Source\CMakeLists.txt"
$VersionRcPath   = Join-Path $RepoRoot "SKSE_Source\version.rc"
$ChangelogPath   = Join-Path $RepoRoot "CHANGELOG.md"

# -----------------------------------------------------------------------------
# Optional -ApplyVersion
# -----------------------------------------------------------------------------
if ($ApplyVersion) {
    Write-Host "--> Applying version $SemVer metadata..." -ForegroundColor Cyan

    if (Test-Path $ManifestJson) {
        $raw = [System.IO.File]::ReadAllText($ManifestJson)
        $updated = [regex]::Replace($raw, '("version"\s*:\s*")[^"]*(")', ('${1}' + $SemVer + '${2}'), 1)
        if ($updated -ne $raw) {
            Write-Utf8NoBom -Path $ManifestJson -Text $updated
            Write-Host ("[UPDATED] {0} -> version = ""{1}""" -f $ManifestJsonRel, $SemVer) -ForegroundColor Green
        }
    }

    if (Test-Path $ManifestYaml) {
        $raw = [System.IO.File]::ReadAllText($ManifestYaml)
        $updated = [regex]::Replace($raw, '(?m)^(\s*version:\s*")[^"]*(")', ('${1}' + $SemVer + '${2}'), 1)
        if ($updated -ne $raw) {
            Write-Utf8NoBom -Path $ManifestYaml -Text $updated
            Write-Host ("[UPDATED] {0} -> version = ""{1}""" -f $ManifestYamlRel, $SemVer) -ForegroundColor Green
        }
    }

    if (Test-Path $CMakePath) {
        $raw = [System.IO.File]::ReadAllText($CMakePath)
        $updated = [regex]::Replace($raw, '(project\(\s*AwwwNet\s+VERSION\s+)[^\s\)]+(\s+LANGUAGES\s+CXX\s*\))', ('${1}' + $SemVer + '${2}'), 1)
        if ($updated -ne $raw) {
            Write-Utf8NoBom -Path $CMakePath -Text $updated
            Write-Host ("[UPDATED] SKSE_Source\CMakeLists.txt -> VERSION {0}" -f $SemVer) -ForegroundColor Green
        }
    }

    if (Test-Path $VersionRcPath) {
        $raw = [System.IO.File]::ReadAllText($VersionRcPath)
        $updated = $raw
        $updated = [regex]::Replace($updated, '(?m)^(\s*FILEVERSION\s+)\d+,\d+,\d+,\d+', ('${1}' + $CommaVer))
        $updated = [regex]::Replace($updated, '(?m)^(\s*PRODUCTVERSION\s+)\d+,\d+,\d+,\d+', ('${1}' + $CommaVer))
        $updated = [regex]::Replace($updated, '(VALUE\s+"FileVersion",\s*")[^"]*(")', ('${1}' + $DotFourVer + '${2}'))
        $updated = [regex]::Replace($updated, '(VALUE\s+"ProductVersion",\s*")[^"]*(")', ('${1}' + $DotFourVer + '${2}'))
        if ($updated -ne $raw) {
            Write-Utf8NoBom -Path $VersionRcPath -Text $updated
            Write-Host ("[UPDATED] SKSE_Source\version.rc -> {0} ({1})" -f $DotFourVer, $CommaVer) -ForegroundColor Green
            Write-Host "[INFO] Run build.ps1 -Reconfigure to embed updated version resources into AwwwNet.dll." -ForegroundColor Cyan
        }
    }
    Write-Host ""
}

# -----------------------------------------------------------------------------
# 1. Version Metadata Sync
# -----------------------------------------------------------------------------
Write-Host "1. Version Metadata Sync" -ForegroundColor Cyan

if (Test-Path $ManifestJson) {
    try {
        $m = [System.IO.File]::ReadAllText($ManifestJson) | ConvertFrom-Json
        if ($m.version -eq $SemVer) { Write-Pass ("{0} version is '{1}'" -f $ManifestJsonRel, $SemVer) }
        else { Write-Fail ("{0} version is '{1}' (expected '{2}')" -f $ManifestJsonRel, $m.version, $SemVer) }
    } catch {
        Write-Fail ("{0} failed JSON parse: {1}" -f $ManifestJsonRel, $_.Exception.Message)
    }
} else { Write-Fail ("Missing {0}" -f $ManifestJsonRel) }

if (Test-Path $ManifestYaml) {
    $yRaw = [System.IO.File]::ReadAllText($ManifestYaml)
    if ($yRaw -match '(?m)^\s*version:\s*"([^"]+)"') {
        if ($Matches[1] -eq $SemVer) { Write-Pass ("{0} version is '{1}'" -f $ManifestYamlRel, $SemVer) }
        else { Write-Fail ("{0} version is '{1}' (expected '{2}')" -f $ManifestYamlRel, $Matches[1], $SemVer) }
    } else { Write-Fail ("Could not parse plugin version in {0}" -f $ManifestYamlRel) }
} else { Write-Fail ("Missing {0}" -f $ManifestYamlRel) }

if (Test-Path $CMakePath) {
    $cRaw = [System.IO.File]::ReadAllText($CMakePath)
    if ($cRaw -match 'project\(\s*AwwwNet\s+VERSION\s+([^\s\)]+)') {
        if ($Matches[1] -eq $SemVer) { Write-Pass ("SKSE_Source\CMakeLists.txt project VERSION is '{0}'" -f $SemVer) }
        else { Write-Fail ("SKSE_Source\CMakeLists.txt VERSION is '{0}' (expected '{1}')" -f $Matches[1], $SemVer) }
    } else { Write-Fail "Could not parse project(AwwwNet VERSION ...) in SKSE_Source\CMakeLists.txt" }
} else { Write-Fail "Missing SKSE_Source\CMakeLists.txt" }

if (Test-Path $VersionRcPath) {
    $rc = [System.IO.File]::ReadAllText($VersionRcPath)
    $ok = ($rc -match ('(?m)^\s*FILEVERSION\s+' + [regex]::Escape($CommaVer) + '\b')) -and
          ($rc -match ('(?m)^\s*PRODUCTVERSION\s+' + [regex]::Escape($CommaVer) + '\b')) -and
          ($rc -match ('VALUE\s+"FileVersion",\s*"' + [regex]::Escape($DotFourVer) + '"')) -and
          ($rc -match ('VALUE\s+"ProductVersion",\s*"' + [regex]::Escape($DotFourVer) + '"'))
    if ($ok) { Write-Pass ("SKSE_Source\version.rc matches '{0}' ({1})" -f $DotFourVer, $CommaVer) }
    else { Write-Fail ("SKSE_Source\version.rc does not match '{0}' ({1})" -f $DotFourVer, $CommaVer) }
} else { Write-Fail "Missing SKSE_Source\version.rc" }

if (Test-Path $ChangelogPath) {
    $cl = [System.IO.File]::ReadAllText($ChangelogPath)
    if ($cl -match ('(?m)^##\s+v?' + [regex]::Escape($SemVer) + '\b')) { Write-Pass ("CHANGELOG.md contains section for {0}" -f $Tag) }
    else { Write-Fail ("CHANGELOG.md is missing a '## {0}' section" -f $Tag) }
} else { Write-Fail "Missing CHANGELOG.md" }
Write-Host ""

# -----------------------------------------------------------------------------
# 2. Release Zip Required Paths
# -----------------------------------------------------------------------------
Write-Host "2. Release Zip Required Paths" -ForegroundColor Cyan

$RequiredPaths = @(
    "Magelight\AwwwNet\views\AwwwNet\index.html",
    "SKSE\Plugins\AwwwNet.dll",
    $ManifestYamlRel,
    $ManifestJsonRel,
    "SKSE\Plugins\SkyrimNet\external\tetherball88.awwwnet\prompts\decisions\awwwnet_relationship_level.prompt",
    "SKSE\Plugins\SkyrimNet\external\tetherball88.awwwnet\prompts\decisions\awwwnet_scene_mood.prompt",
    "SKSE\Plugins\SkyrimNet\external\tetherball88.awwwnet\prompts\submodules\system_head\0205_awww_scene.prompt",
    "SKSE\Plugins\SkyrimNet\external\tetherball88.awwwnet\prompts\submodules\user_final_instructions\0806_awww_transient_cue.prompt"
)
foreach ($rel in $RequiredPaths) {
    if (Test-Path (Join-Path $RepoRoot $rel)) { Write-Pass ("Present: {0}" -f $rel) }
    else { Write-Fail ("Missing required release path: {0}" -f $rel) }
}
Write-Host ""

# -----------------------------------------------------------------------------
# 3. SKSE Plugin DLL Checks
# -----------------------------------------------------------------------------
Write-Host "3. SKSE Plugin DLL Checks" -ForegroundColor Cyan

$DeployedDll = Join-Path $RepoRoot "SKSE\Plugins\AwwwNet.dll"
$BuiltDll    = Join-Path $RepoRoot "SKSE_Source\build\release\Release\AwwwNet.dll"

if (Test-Path $DeployedDll) {
    if (Test-Path $BuiltDll) {
        $dHash = (Get-FileHash -Path $DeployedDll -Algorithm SHA256).Hash
        $bHash = (Get-FileHash -Path $BuiltDll -Algorithm SHA256).Hash
        if ($dHash -eq $bHash) { Write-Pass "SKSE\Plugins\AwwwNet.dll matches Release build output (SHA-256)" }
        else { Write-Fail "SKSE\Plugins\AwwwNet.dll differs from SKSE_Source\build\release\Release\AwwwNet.dll (close SkyrimSE.exe and rebuild/copy)" }
    } else {
        Write-Warn "SKSE_Source\build\release\Release\AwwwNet.dll not present locally; cannot compare hash"
    }

    $dllTime = (Get-Item $DeployedDll).LastWriteTimeUtc
    $cppSources = Get-ChildItem -Path (Join-Path $RepoRoot "SKSE_Source") -Recurse -File | Where-Object {
        $_.FullName -notmatch '[\\/]build[\\/]' -and
        ($_.Extension -in ".cpp", ".h", ".hpp" -or $_.Name -in "CMakeLists.txt", "version.rc")
    }
    $staleCpp = @($cppSources | Where-Object { $_.LastWriteTimeUtc -gt $dllTime.AddSeconds(2) })
    if ($staleCpp.Count -eq 0) { Write-Pass "SKSE\Plugins\AwwwNet.dll is newer than all SKSE_Source files" }
    else { Write-Fail ("SKSE\Plugins\AwwwNet.dll is older than: {0}" -f (($staleCpp | ForEach-Object { $_.Name }) -join ", ")) }

    $fvi = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($DeployedDll)
    $numVer = "{0}.{1}.{2}.{3}" -f $fvi.FileMajorPart, $fvi.FileMinorPart, $fvi.FileBuildPart, $fvi.FilePrivatePart
    if ($fvi.FileVersion -eq $DotFourVer -and $numVer -eq $DotFourVer) {
        Write-Pass ("Embedded DLL FileVersion is '{0}'" -f $DotFourVer)
    } else {
        Write-Fail ("Embedded DLL FileVersion is '{0}' (expected '{1}')" -f $fvi.FileVersion, $DotFourVer)
    }
}
Write-Host ""

# -----------------------------------------------------------------------------
# 4. Config Path Parity & Release Hygiene
# -----------------------------------------------------------------------------
Write-Host "4. Config Parity & Release Hygiene" -ForegroundColor Cyan

$ConfigCpp = Join-Path $RepoRoot "SKSE_Source\src\Config.cpp"
if ((Test-Path $ConfigCpp) -and (Test-Path $ManifestYaml)) {
    $cppPaths  = [regex]::Matches([System.IO.File]::ReadAllText($ConfigCpp), '"(awww\.[a-zA-Z0-9_.]+)"') | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique
    $yamlPaths = [regex]::Matches([System.IO.File]::ReadAllText($ManifestYaml), 'path:\s*"(awww\.[a-zA-Z0-9_.]+)"') | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique
    $missYaml  = @($cppPaths | Where-Object { $_ -notin $yamlPaths })
    $missCpp   = @($yamlPaths | Where-Object { $_ -notin $cppPaths })
    if ($missYaml.Count -eq 0 -and $missCpp.Count -eq 0) {
        Write-Pass ("All {0} config paths match between Config.cpp and manifest.yaml" -f $cppPaths.Count)
    } else {
        if ($missYaml.Count -gt 0) { Write-Fail ("Config paths missing from manifest.yaml: {0}" -f ($missYaml -join ", ")) }
        if ($missCpp.Count -gt 0)  { Write-Fail ("Config paths unused in Config.cpp: {0}" -f ($missCpp -join ", ")) }
    }
}

$ArtifactExts = @(".pdb", ".iobj", ".ipdb", ".ilk", ".exp", ".lib", ".tmp", ".bak", ".orig", ".log")
$StrayFiles = @()
foreach ($folder in @("Magelight", "SKSE")) {
    $full = Join-Path $RepoRoot $folder
    if (Test-Path $full) {
        $StrayFiles += Get-ChildItem -Path $full -Recurse -File | Where-Object { $_.Extension -in $ArtifactExts }
    }
}
if ($StrayFiles.Count -eq 0) {
    Write-Pass "No stray debug/temp files inside Magelight/ or SKSE/"
} else {
    foreach ($sf in $StrayFiles) { Write-Fail ("Stray artifact: {0}" -f $sf.FullName) }
}
Write-Host ""

Write-Host ("Summary: {0} PASS, {1} WARN, {2} FAIL" -f $script:PassCount, $script:WarnCount, $script:FailCount) -ForegroundColor Cyan
if ($script:FailCount -gt 0) { exit 1 }
exit 0

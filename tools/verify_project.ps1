param(
    [string]$BuildDir = "build\Desktop_Qt_6_11_1_MinGW_64_bit-Debug"
)

$ErrorActionPreference = "Stop"

$repoRoot = Resolve-Path (Join-Path $PSScriptRoot "..")
$resolvedBuildDir = Resolve-Path (Join-Path $repoRoot $BuildDir)
$unitsPath = Join-Path $repoRoot "data\units.json"
$skillsPath = Join-Path $repoRoot "data\skills.json"
$equipmentPath = Join-Path $repoRoot "data\equipment.json"
$traitsPath = Join-Path $repoRoot "data\traits.json"
$eventsPath = Join-Path $repoRoot "data\events.json"
$enemyWavesPath = Join-Path $repoRoot "data\enemy_waves.json"

$unitsConfig = Get-Content -LiteralPath $unitsPath -Raw -Encoding UTF8 | ConvertFrom-Json
$skillsConfig = Get-Content -LiteralPath $skillsPath -Raw -Encoding UTF8 | ConvertFrom-Json
$equipmentConfig = Get-Content -LiteralPath $equipmentPath -Raw -Encoding UTF8 | ConvertFrom-Json
$traitsConfig = Get-Content -LiteralPath $traitsPath -Raw -Encoding UTF8 | ConvertFrom-Json
$eventsConfig = Get-Content -LiteralPath $eventsPath -Raw -Encoding UTF8 | ConvertFrom-Json
$enemyWavesConfig = Get-Content -LiteralPath $enemyWavesPath -Raw -Encoding UTF8 | ConvertFrom-Json

$skillTypes = @{}
foreach ($skill in $skillsConfig.skills) {
    $skillTypes[$skill.type] = $true
}

$unitNames = @{}
foreach ($unit in $unitsConfig.units) {
    if (-not $unit.name) {
        throw "units.json contains a unit without name."
    }
    $unitNames[$unit.name] = $true
    if (-not $skillTypes.ContainsKey($unit.skillType)) {
        throw "Unit '$($unit.name)' references missing skill '$($unit.skillType)'."
    }
}

foreach ($equipment in $equipmentConfig.equipment) {
    if (-not $equipment.type -or -not $equipment.name) {
        throw "equipment.json contains invalid equipment."
    }
}

foreach ($trait in $traitsConfig.traits) {
    if (-not $trait.name -or -not $trait.thresholds) {
        throw "traits.json contains invalid trait."
    }
}

foreach ($event in $eventsConfig.events) {
    if (-not $event.key -or $event.every -le 0) {
        throw "events.json contains invalid event."
    }
}

foreach ($enemy in $enemyWavesConfig.enemies) {
    if (-not $unitNames.ContainsKey($enemy.name)) {
        throw "Enemy wave references missing unit '$($enemy.name)'."
    }
}

$originalPath = $env:PATH
Push-Location $resolvedBuildDir
try {
    cmake --build .
    if ($LASTEXITCODE -ne 0) {
        throw "Build failed with code $LASTEXITCODE."
    }

    $cache = @{}
    foreach ($line in Get-Content -LiteralPath "CMakeCache.txt" -Encoding UTF8) {
        if ($line -match '^(\w+):\w+=(.+)$') {
            $cache[$Matches[1]] = $Matches[2]
        }
    }
    if ($cache.Qt6_DIR) {
        $qtBin = Join-Path $cache.Qt6_DIR "../../../bin"
        $env:PATH = "$qtBin;$env:PATH"
    }
    if ($cache.CMAKE_CXX_COMPILER) {
        $compilerBin = Split-Path $cache.CMAKE_CXX_COMPILER -Parent
        $env:PATH = "$compilerBin;$env:PATH"
    }
    if ($cache.BUILD_TESTING -in @("ON", "TRUE", "YES", "1")) {
        if (-not (Test-Path -LiteralPath "SyneraTests.exe")) {
            throw "Testing is enabled, but SyneraTests.exe is missing."
        }
        ctest --output-on-failure
        if ($LASTEXITCODE -ne 0) {
            throw "Regression tests failed with code $LASTEXITCODE."
        }
    }

    $exe = Join-Path $resolvedBuildDir "Synera_Starter.exe"
    if (-not (Test-Path -LiteralPath $exe)) {
        throw "Executable not found: $exe"
    }

    $process = Start-Process -FilePath $exe -WorkingDirectory $resolvedBuildDir -WindowStyle Hidden -PassThru
    try {
        if ($process.WaitForExit(3000)) {
            throw "Application exited early with code $($process.ExitCode)."
        }
    } finally {
        if (-not $process.HasExited) {
            Stop-Process -Id $process.Id
        }
        $process.Dispose()
    }

    Write-Host "Verification passed."
} finally {
    $env:PATH = $originalPath
    Pop-Location
}

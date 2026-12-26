$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$buildDir = Join-Path $repoRoot "build\windows\platform\windows"
$phpDir   = Join-Path $repoRoot ".cache\php-win\runtime"
$distDir  = Join-Path $repoRoot "dist"
$stageDir = Join-Path $distDir "triad-windows-x64"
$zipPath  = Join-Path $distDir "triad-windows-x64.zip"
$shaPath  = "$zipPath.sha256"

if (-not (Test-Path (Join-Path $buildDir "triad_windows.exe"))) {
    throw "triad_windows.exe not found at $buildDir. Build it first."
}

Remove-Item -Recurse -Force $stageDir, $zipPath, $shaPath -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path $stageDir, (Join-Path $stageDir "ext"), (Join-Path $stageDir "templates") | Out-Null

Copy-Item (Join-Path $buildDir "triad_windows.exe") $stageDir
Copy-Item (Join-Path $phpDir "php8.dll") $stageDir
Copy-Item (Join-Path $repoRoot "js-sdk\triad.js") $stageDir
Copy-Item (Join-Path $repoRoot "LICENSE") $stageDir
Copy-Item (Join-Path $repoRoot "THIRD_PARTY_NOTICES") $stageDir
Copy-Item (Join-Path $repoRoot "README.md") $stageDir

foreach ($extDll in @("php_sqlite3.dll", "php_pdo_sqlite.dll")) {
    $src = Join-Path $phpDir "ext\$extDll"
    if (Test-Path $src) {
        Copy-Item $src (Join-Path $stageDir "ext\$extDll")
    }
}

Copy-Item -Recurse (Join-Path $repoRoot "templates\hello") (Join-Path $stageDir "templates\hello")
Copy-Item -Recurse (Join-Path $repoRoot "templates\notes") (Join-Path $stageDir "templates\notes")

Compress-Archive -Path "$stageDir\*" -DestinationPath $zipPath -CompressionLevel Optimal
$hash = (Get-FileHash -Path $zipPath -Algorithm SHA256).Hash.ToLower()
"$hash  triad-windows-x64.zip" | Set-Content -Path $shaPath -Encoding ASCII

Write-Host "Packaged: $zipPath"
Write-Host "SHA-256:  $hash"
Get-Item $zipPath | Select-Object Name, Length

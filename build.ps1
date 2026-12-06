param(
    [switch]$Release,
    [switch]$Clean
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$qt = if ($env:LT_QT_ROOT) { $env:LT_QT_ROOT } else { 'C:\Qt\6.5.3\mingw_64' }
$kitConfig = Join-Path $qt 'mkspecs\qconfig.pri'
if (-not ((Test-Path -LiteralPath $kitConfig) -and
          (Test-Path -LiteralPath (Join-Path $qt 'plugins\platforms\qwindows.dll')) -and
          (Test-Path -LiteralPath (Join-Path $qt 'lib\libQt6Multimedia.a')))) {
    throw 'Qt 6 MinGW x64 with Qt Multimedia was not found. Set LT_QT_ROOT to the Qt kit directory.'
}
$kitRoot = Split-Path (Split-Path (Resolve-Path -LiteralPath $qt).Path)
$kitData = ConvertFrom-StringData -StringData ((Get-Content -LiteralPath $kitConfig |
    Where-Object { $_ -match '^(QT_VERSION|QT_GCC_(MAJOR|MINOR|PATCH)_VERSION)\s*=' }) -join "`n")
$gccComponents = @($kitData.QT_GCC_MAJOR_VERSION, $kitData.QT_GCC_MINOR_VERSION, $kitData.QT_GCC_PATCH_VERSION)
if (($gccComponents | Where-Object { $_ -match '^\d+$' }).Count -ne 3) {
    throw "Cannot read the Qt kit's GCC version from $kitConfig."
}
$expectedGcc = $gccComponents -join '.'

$compilerBin = if ($env:LT_MINGW_BIN) { $env:LT_MINGW_BIN }
               else { Join-Path $kitRoot ("Tools\mingw{0}_64\bin" -f ($gccComponents -join '')) }
$gcc = Join-Path $compilerBin 'g++.exe'
if (-not (Test-Path -LiteralPath $gcc)) {
    throw "Qt $($kitData.QT_VERSION) requires MinGW GCC $expectedGcc. Set LT_MINGW_BIN to its bin directory."
}
$actualGcc = & $gcc -dumpfullversion
if ($LASTEXITCODE -ne 0 -or $actualGcc -ne $expectedGcc) {
    throw "Qt $($kitData.QT_VERSION) requires GCC $expectedGcc, found $actualGcc in $compilerBin."
}
$gccTarget = & $gcc -dumpmachine
if ($LASTEXITCODE -ne 0 -or $gccTarget -ne 'x86_64-w64-mingw32') {
    throw "Expected an x64 MinGW compiler, found $gccTarget."
}

$qtBin = Join-Path $qt 'bin'
$env:Path = "$compilerBin;$qtBin;$env:Path"
$out = Join-Path $root 'build\LineTanks'
New-Item -ItemType Directory -Force -Path $out | Out-Null

$modules = @('Widgets', 'Multimedia', 'Gui', 'Network', 'Core')
$includes = @("-I$root\src", "-I$qt\include") + @($modules | ForEach-Object { "-I$qt\include\Qt$_" })
$libs = @("-L$qt\lib") + @($modules | ForEach-Object { "-lQt6$_" })
$sources = @(Get-ChildItem -LiteralPath (Join-Path $root 'src') -Recurse -File -Filter '*.cpp' |
    Sort-Object FullName | ForEach-Object { $_.FullName })
$opt = if ($Release) { '-O2' } else { '-O1' }
$exe = Join-Path $out 'line-tanks.exe'

Write-Host "Building with Qt $($kitData.QT_VERSION) and MinGW-w64 GCC $actualGcc"
& $gcc -std=c++20 $opt -DUNICODE -D_UNICODE -DQT_NO_DEBUG @includes @sources @libs -o $exe
if ($LASTEXITCODE -ne 0) { throw "Compilation failed ($LASTEXITCODE)." }

$deployOptions = @('--release', '--no-compiler-runtime', '--no-translations', '--no-opengl-sw')
if ($Clean) { $deployOptions += '--force' }
$deployTool = Join-Path $qtBin 'windeployqt.exe'
$deployed = $false
if (Test-Path -LiteralPath $deployTool) {
    $deployOutput = & $deployTool @deployOptions $exe 2>&1
    $deployed = $LASTEXITCODE -eq 0
}
if ($deployed) {
    $deployOutput | Write-Output
} else {
    foreach ($module in $modules) {
        Copy-Item -LiteralPath (Join-Path $qtBin "Qt6$module.dll") -Destination $out -Force
    }
    $pluginFiles = @('platforms\qwindows.dll', 'platforms\qoffscreen.dll')
    if (Test-Path -LiteralPath (Join-Path $qt 'plugins\multimedia\windowsmediaplugin.dll')) {
        $pluginFiles += 'multimedia\windowsmediaplugin.dll'
    } else {
        $pluginFiles += 'multimedia\ffmpegmediaplugin.dll'
        Get-ChildItem -LiteralPath $qtBin -File | Where-Object Name -Match '^(avcodec|avformat|avutil|swresample|swscale)-\d+\.dll$' |
            Copy-Item -Destination $out -Force
    }
    foreach ($plugin in $pluginFiles) {
        $source = Join-Path (Join-Path $qt 'plugins') $plugin
        if (-not (Test-Path -LiteralPath $source)) { continue }
        $target = Join-Path $out $plugin
        New-Item -ItemType Directory -Force -Path (Split-Path $target) | Out-Null
        Copy-Item -LiteralPath $source -Destination $target -Force
    }
}
$qtConf = Join-Path $out 'qt.conf'
"[Paths]`nPrefix = .`nPlugins = ." | Set-Content -LiteralPath $qtConf -Encoding ascii

foreach ($dll in @('libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll')) {
    $runtime = Join-Path $compilerBin $dll
    Copy-Item -LiteralPath $runtime -Destination $out -Force
}

$gameAssets = Join-Path $out 'assets'
New-Item -ItemType Directory -Force -Path $gameAssets | Out-Null
foreach ($name in @('atlas.png', 'atlas.json', 'audio', 'industrial', 'skill-icons', 'health-pickup.png', 'music', 'THIRD_PARTY.md')) {
    Copy-Item -LiteralPath (Join-Path (Join-Path $root 'assets') $name) -Destination $gameAssets -Recurse -Force
}

$qtLicenses = Join-Path (Split-Path (Split-Path $qt)) 'Licenses\LICENSE'
if (Test-Path -LiteralPath $qtLicenses) {
    Copy-Item -LiteralPath $qtLicenses -Destination (Join-Path $out 'Qt-LICENSE.txt') -Force
}
Write-Host "Build ready at $exe"
exit 0

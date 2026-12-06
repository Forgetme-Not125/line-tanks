param(
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$GameArgs
)

$ErrorActionPreference = 'Stop'
$exe = Join-Path $PSScriptRoot 'build\LineTanks\line-tanks.exe'
if (-not (Test-Path -LiteralPath $exe) -or
    -not (Test-Path -LiteralPath (Join-Path (Split-Path $exe) 'Qt6Core.dll'))) {
    & (Join-Path $PSScriptRoot 'build.ps1')
}
& $exe @GameArgs
exit $LASTEXITCODE

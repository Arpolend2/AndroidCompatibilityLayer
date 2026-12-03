param(
    [Parameter(Mandatory = $true)][string]$Jdk,
    [Parameter(Mandatory = $true)][string]$Output
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
New-Item -ItemType Directory -Force $Output | Out-Null
$sources = @(Get-ChildItem (Join-Path $root 'core\tests\store-icons') -Recurse -Filter '*.java' |
    ForEach-Object { $_.FullName })
$sources += Join-Path $root 'core\framework-overlay\megler\AuroraStoreIcons.java'
$sources += Join-Path $root 'core\framework-overlay\megler\AuroraIconPixels.java'
& (Join-Path $Jdk 'bin\javac.exe') -source 8 -target 8 -encoding UTF-8 -d $Output $sources
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp $Output megler.AuroraIconPixelsTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
foreach ($mode in @('normal', 'obfuscated', 'current', 'package', 'missing', 'rejected')) {
    & (Join-Path $Jdk 'bin\java.exe') -cp $Output megler.AuroraStoreIconsTest $mode
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

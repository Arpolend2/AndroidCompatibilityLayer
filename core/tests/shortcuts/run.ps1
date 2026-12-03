param(
    [Parameter(Mandatory = $true)][string]$Jdk,
    [Parameter(Mandatory = $true)][string]$FrameworkClasses,
    [Parameter(Mandatory = $true)][string]$Output
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
New-Item -ItemType Directory -Force $Output | Out-Null
$javac = Join-Path $Jdk 'bin\javac.exe'
$java = Join-Path $Jdk 'bin\java.exe'
$sources = @(
    (Join-Path $root 'core\framework-overlay\android\content\pm\ShortcutInfo.java'),
    (Join-Path $root 'core\framework-overlay\android\content\pm\ShortcutManager.java'),
    (Join-Path $root 'core\framework-overlay\megler\Shortcuts.java'),
    (Join-Path $PSScriptRoot 'megler\Native.java'),
    (Join-Path $PSScriptRoot 'megler\Manifest.java'),
    (Join-Path $PSScriptRoot 'megler\AppRunner.java'),
    (Join-Path $PSScriptRoot 'megler\ShortcutsNative.java'),
    (Join-Path $PSScriptRoot 'ShortcutTest.java'),
    (Join-Path $PSScriptRoot 'megler\BridgeJavaTest.java')
)
& $javac -source 8 -target 8 -encoding UTF-8 -cp $FrameworkClasses -d $Output $sources
if ($LASTEXITCODE -ne 0) { throw 'shortcut test compilation failed' }
& $java -cp "$Output;$FrameworkClasses" ShortcutTest
if ($LASTEXITCODE -ne 0) { throw 'shortcut test failed' }
foreach ($scenario in @('resume', 'stale')) {
    & $java -cp "$Output;$FrameworkClasses" megler.BridgeJavaTest $scenario
    if ($LASTEXITCODE -ne 0) { throw "shortcut bridge test failed: $scenario" }
}

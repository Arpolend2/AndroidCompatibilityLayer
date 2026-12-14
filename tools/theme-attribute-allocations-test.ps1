param(
    [Parameter(Mandatory = $true)][string]$Jdk,
    [Parameter(Mandatory = $true)][string]$FrameworkClasses,
    [Parameter(Mandatory = $true)][string]$WidgetClasses,
    [Parameter(Mandatory = $true)][string]$Output,
    [string]$Baseline
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$javac = Join-Path $Jdk 'bin\javac.exe'
$java = Join-Path $Jdk 'bin\java.exe'
$source = Join-Path $root 'core\framework-overlay\android\content\res\Resources.java'
if ($Baseline) { $source = $Baseline }
foreach ($path in @($javac, $java, $source, $FrameworkClasses, $WidgetClasses)) {
    if (-not (Test-Path -LiteralPath $path)) { throw "Missing test dependency: $path" }
}
if (Test-Path -LiteralPath $Output) { throw 'Use a new isolated test output directory.' }
New-Item -ItemType Directory -Path $Output | Out-Null
if ($Baseline) {
    $target = Join-Path $Output 'Resources.java'
    Copy-Item -LiteralPath $source -Destination $target
    $source = $target
}
$sources = @(
    $source,
    (Join-Path $root 'core\framework\src\android\content\res\TypedArray.java'),
    (Join-Path $root 'core\framework\src\android\util\SparseArray.java'),
    (Join-Path $root 'core\framework\src\android\util\SparseIntArray.java'),
    (Join-Path $root 'core\tests\aurora-widget-style\ThemeAttributeAllocationsTest.java')
)
& $javac -source 8 -target 8 -encoding UTF-8 -cp "$WidgetClasses;$FrameworkClasses" -d $Output @sources
if ($LASTEXITCODE -ne 0) { throw 'Theme test compilation failed.' }
$cp = "$Output;$WidgetClasses\geometry-stubs;$WidgetClasses;$WidgetClasses\icon-stubs;$FrameworkClasses"
$typedArrayPool = 'true'
if ($Baseline) { $typedArrayPool = 'false' }
foreach ($test in @('android.content.res.ThemeAttributeAllocationsTest', 'android.content.res.PlatformDefaultStyleTest')) {
    & $java "-Dmegler.typedarray.pool=$typedArrayPool" -XX:-DoEscapeAnalysis -cp $cp $test
    if ($LASTEXITCODE -ne 0) { throw "Theme test failed: $test" }
}

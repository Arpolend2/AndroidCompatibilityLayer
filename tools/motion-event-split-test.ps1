param(
    [Parameter(Mandatory = $true)][string]$Jdk,
    [Parameter(Mandatory = $true)][string]$FrameworkClasses,
    [Parameter(Mandatory = $true)][string]$Output,
    [string]$Baseline
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$javac = Join-Path $Jdk 'bin\javac.exe'
$java = Join-Path $Jdk 'bin\java.exe'
$source = Join-Path $root 'core\framework\src\android\view\MotionEvent.java'
if ($Baseline) { $source = $Baseline }
foreach ($path in @($javac, $java, $source, $FrameworkClasses)) {
    if (-not (Test-Path -LiteralPath $path)) { throw "Missing test dependency: $path" }
}
if (Test-Path -LiteralPath $Output) { throw 'Use a new isolated test output directory.' }
New-Item -ItemType Directory -Path $Output | Out-Null
if ($Baseline) {
    $target = Join-Path $Output 'MotionEvent.java'
    Copy-Item -LiteralPath $source -Destination $target
    $source = $target
}
& $javac -source 8 -target 8 -encoding UTF-8 -cp $FrameworkClasses -d $Output $source (Join-Path $root 'core\tests\frame-allocations\MotionEventSplitTest.java')
if ($LASTEXITCODE -ne 0) { throw 'MotionEvent test compilation failed.' }
& $java -XX:-DoEscapeAnalysis -cp "$Output;$FrameworkClasses" android.view.MotionEventSplitTest
if ($LASTEXITCODE -ne 0) { throw 'MotionEvent test failed.' }

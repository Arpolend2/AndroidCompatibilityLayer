param(
    [Parameter(Mandatory = $true)][string]$Jdk,
    [Parameter(Mandatory = $true)][string]$FrameworkClasses,
    [Parameter(Mandatory = $true)][string]$Output,
    [string]$Baseline,
    [string]$ValueBaseline
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$javac = Join-Path $Jdk 'bin\javac.exe'
$java = Join-Path $Jdk 'bin\java.exe'
$source = Join-Path $root 'core\framework\src\android\animation\Animator.java'
if ($Baseline) { $source = $Baseline }
foreach ($path in @($javac, $java, $source, $FrameworkClasses)) {
    if (-not (Test-Path -LiteralPath $path)) { throw "Missing test dependency: $path" }
}
if (Test-Path -LiteralPath $Output) { throw 'Use a new isolated test output directory.' }
New-Item -ItemType Directory -Path $Output | Out-Null
if ($Baseline) {
    $target = Join-Path $Output 'Animator.java'
    Copy-Item -LiteralPath $source -Destination $target
    $source = $target
}
$valueSource = Join-Path $root 'core\framework\src\android\animation\ValueAnimator.java'
if ($ValueBaseline) {
    if (-not (Test-Path -LiteralPath $ValueBaseline)) { throw "Missing test dependency: $ValueBaseline" }
    $valueSource = Join-Path $Output 'ValueAnimator.java'
    Copy-Item -LiteralPath $ValueBaseline -Destination $valueSource
}
& $javac -source 8 -target 8 -encoding UTF-8 -cp $FrameworkClasses -d $Output $source $valueSource (Join-Path $root 'core\framework\src\android\animation\AnimatorSet.java') (Join-Path $root 'core\tests\frame-allocations\AnimatorListenersTest.java') (Join-Path $root 'core\tests\frame-allocations\ValueAnimatorUpdateTest.java')
if ($LASTEXITCODE -ne 0) { throw 'Animator test compilation failed.' }
foreach ($test in @('android.animation.AnimatorListenersTest', 'android.animation.ValueAnimatorUpdateTest')) {
    & $java -XX:-DoEscapeAnalysis -cp "$Output;$FrameworkClasses" $test
    if ($LASTEXITCODE -ne 0) { throw "Animator test failed: $test" }
}

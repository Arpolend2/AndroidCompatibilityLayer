param(
    [Parameter(Mandatory = $true)][string]$Jdk,
    [Parameter(Mandatory = $true)][string]$FrameworkClasses,
    [Parameter(Mandatory = $true)][string]$Output,
    [switch]$Baseline
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$javac = Join-Path $Jdk 'bin\javac.exe'
$java = Join-Path $Jdk 'bin\java.exe'
foreach ($path in @($javac, $java, $FrameworkClasses)) {
    if (-not (Test-Path -LiteralPath $path)) { throw "Missing test dependency: $path" }
}
if (Test-Path -LiteralPath $Output) { throw 'Use a new isolated test output directory.' }
New-Item -ItemType Directory -Path $Output | Out-Null
$layout = Join-Path $root 'core\framework\src\android\text\StaticLayout.java'
if ($Baseline) {
    $content = & git -C $root show 'HEAD:core/framework/src/android/text/StaticLayout.java'
    if ($LASTEXITCODE -ne 0) { throw 'Baseline StaticLayout source unavailable.' }
    $layout = Join-Path $Output 'StaticLayout.java'
    [System.IO.File]::WriteAllText($layout, ($content -join "`n"), [System.Text.UTF8Encoding]::new($false))
}
$sources = @(
    (Join-Path $root 'core\tests\frame-allocations\text-stubs\megler\Gfx.java'),
    (Join-Path $root 'core\tests\frame-allocations\StaticLayoutAllocationsTest.java'),
    $layout
)
foreach ($name in @('SpannableStringInternal', 'SpannableStringBuilder', 'SpannableString', 'SpannedString')) {
    $sources += Join-Path $root "core\framework\src\android\text\$name.java"
}
& $javac -source 8 -target 8 -encoding UTF-8 -cp $FrameworkClasses -d $Output @sources
if ($LASTEXITCODE -ne 0) { throw 'Text allocation test compilation failed.' }
$options = @('-XX:-DoEscapeAnalysis')
if ($Baseline) { $options += '-Dframe.allocations.baseline=true' }
& $java @options -cp "$Output;$FrameworkClasses" android.text.StaticLayoutAllocationsTest
if ($LASTEXITCODE -ne 0) { throw 'Text allocation tests failed.' }

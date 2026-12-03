param(
    [Parameter(Mandatory = $true)][string]$Jdk,
    [Parameter(Mandatory = $true)][string]$FrameworkClasses,
    [Parameter(Mandatory = $true)][string]$Output,
    [string]$BaselineLayout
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
$layout = Join-Path $root 'core\framework\src\android\text\Layout.java'
if ($BaselineLayout) {
    $content = [System.IO.File]::ReadAllText($BaselineLayout)
    $layout = Join-Path $Output 'Layout.java'
    [System.IO.File]::WriteAllText($layout, $content, [System.Text.UTF8Encoding]::new($false))
}
$sources = @(
    (Join-Path $root 'core\tests\frame-allocations\text-shaping-stubs\megler\Gfx.java'),
    (Join-Path $root 'core\tests\frame-allocations\text-draw-stubs\android\graphics\Canvas.java'),
    (Join-Path $root 'core\tests\frame-allocations\LayoutDrawMeasurementTest.java'),
    (Join-Path $root 'core\framework-overlay\megler\TextRuns.java'),
    (Join-Path $root 'core\framework\src\android\text\SpannableStringInternal.java'),
    (Join-Path $root 'core\framework\src\android\text\SpannableStringBuilder.java'),
    (Join-Path $root 'core\framework\src\android\text\SpannableString.java'),
    (Join-Path $root 'core\framework\src\android\text\SpannedString.java'),
    $layout
)
& $javac -source 8 -target 8 -encoding UTF-8 -cp $FrameworkClasses -d $Output @sources
if ($LASTEXITCODE -ne 0) { throw 'Text drawing test compilation failed.' }
$options = @('-Djava.awt.headless=true', '-XX:-DoEscapeAnalysis', '-Xms512m', '-Xmx512m')
if ($BaselineLayout) { $options += '-Dtext.draw.baseline=true' }
& $java @options -cp "$Output;$FrameworkClasses" android.text.LayoutDrawMeasurementTest
if ($LASTEXITCODE -ne 0) { throw 'Text drawing test failed.' }

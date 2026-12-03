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
$source = Join-Path $root 'core\framework-overlay\android\graphics\BitmapFactory.java'
if ($Baseline) { $source = $Baseline }
foreach ($path in @($javac, $java, $source, $FrameworkClasses)) {
    if (-not (Test-Path -LiteralPath $path)) { throw "Missing test dependency: $path" }
}
if (Test-Path -LiteralPath $Output) { throw 'Use a new isolated test output directory.' }
New-Item -ItemType Directory -Path $Output | Out-Null
if ($Baseline) {
    $target = Join-Path $Output 'BitmapFactory.java'
    Copy-Item -LiteralPath $source -Destination $target
    $source = $target
}
$test = Join-Path $root 'core\tests\bitmap-stream\BitmapStreamTest.java'
$stub = Join-Path $root 'core\tests\bitmap-stream\stubs\megler\Gfx.java'
$nativeStub = Join-Path $root 'core\tests\bitmap-stream\stubs\megler\Native.java'
& $javac -source 8 -target 8 -encoding UTF-8 -cp $FrameworkClasses -d $Output $stub $nativeStub $source $test
if ($LASTEXITCODE -ne 0) { throw 'Bitmap stream test compilation failed.' }
& $java -XX:-DoEscapeAnalysis -cp "$Output;$FrameworkClasses" android.graphics.BitmapStreamTest
if ($LASTEXITCODE -ne 0) { throw 'Bitmap stream test failed.' }

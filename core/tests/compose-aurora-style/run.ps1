param(
    [Parameter(Mandatory = $true)][string]$Jdk,
    [Parameter(Mandatory = $true)][string]$FrameworkClasses,
    [Parameter(Mandatory = $true)][string]$Output
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$javac = Join-Path $Jdk 'bin\javac.exe'
$java = Join-Path $Jdk 'bin\java.exe'
foreach ($path in @($javac, $java, $FrameworkClasses)) {
    if (-not (Test-Path -LiteralPath $path)) { throw "Missing test dependency: $path" }
}
if (Test-Path -LiteralPath $Output) { throw 'Use a new isolated test output directory.' }
New-Item -ItemType Directory -Path $Output | Out-Null
$stubs = Join-Path $PSScriptRoot 'stubs\megler'
$renderNode = Join-Path $root 'core\framework-overlay\android\graphics\RenderNode.java'
$test = Join-Path $PSScriptRoot 'RenderNodeLayerColorTest.java'
$nativeStub = Join-Path $stubs 'Native.java'
$gfxStub = Join-Path $stubs 'Gfx.java'
& $javac -source 8 -target 8 -cp $FrameworkClasses -d $Output $nativeStub $gfxStub $renderNode $test
if ($LASTEXITCODE -ne 0) { throw 'Compose graphics-layer color test compilation failed.' }
& $java -cp "$Output;$FrameworkClasses" android.graphics.RenderNodeLayerColorTest
if ($LASTEXITCODE -ne 0) { throw 'Compose graphics-layer color tests failed.' }

param(
    [Parameter(Mandatory = $true)][string]$Jdk,
    [Parameter(Mandatory = $true)][string]$FrameworkClasses,
    [Parameter(Mandatory = $true)][string]$Output,
    [string]$ResourcesSource,
    [string]$ResourcesImplSource,
    [ValidateSet('cached', 'baseline')][string]$Mode = 'cached'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
if (-not $ResourcesSource) {
    $ResourcesSource = Join-Path $root 'core\framework-overlay\android\content\res\Resources.java'
}
if (-not $ResourcesImplSource) {
    $ResourcesImplSource = Join-Path $root 'core\framework-overlay\android\content\res\ResourcesImpl.java'
}
$javac = Join-Path $Jdk 'bin\javac.exe'
$java = Join-Path $Jdk 'bin\java.exe'
$test = Join-Path $PSScriptRoot 'ResourcesThemeColorCacheTest.java'
foreach ($path in @($javac, $java, $ResourcesSource, $ResourcesImplSource, $FrameworkClasses, $test)) {
    if (-not (Test-Path -LiteralPath $path)) { throw "Missing test dependency: $path" }
}
if (Test-Path -LiteralPath $Output) { throw 'Use a new isolated test output directory.' }
New-Item -ItemType Directory -Path $Output | Out-Null
$xmlStubs = Get-ChildItem (Join-Path $root 'core\framework\stubs\org\xmlpull\v1\*.java') |
    ForEach-Object { $_.FullName }
& $javac -source 8 -target 8 -encoding UTF-8 -cp $FrameworkClasses -d $Output `
    $xmlStubs `
    (Join-Path $root 'core\tests\aurora-widget-style\stubs\megler\Native.java') `
    (Join-Path $root 'core\framework-overlay\megler\MaterialYouColors.java') `
    (Join-Path $root 'core\framework\src\android\content\res\XmlBlock.java') `
    $ResourcesSource $ResourcesImplSource $test
if ($LASTEXITCODE -ne 0) { throw 'Resource theme cache test compilation failed.' }
& $java -cp "$Output;$FrameworkClasses" android.content.res.ResourcesThemeColorCacheTest $Mode
if ($LASTEXITCODE -ne 0) { throw "Resource theme cache test failed ($Mode)." }

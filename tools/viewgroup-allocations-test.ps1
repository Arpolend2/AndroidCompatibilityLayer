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
$group = Join-Path $root 'core\framework-overlay\android\view\ViewGroup.java'
if ($Baseline) {
    $content = & git -C $root show 'HEAD:core/framework-overlay/android/view/ViewGroup.java'
    if ($LASTEXITCODE -ne 0) { throw 'Baseline ViewGroup source unavailable.' }
    $group = Join-Path $Output 'ViewGroup.java'
    [System.IO.File]::WriteAllText($group, ($content -join "`n"), [System.Text.UTF8Encoding]::new($false))
}
$sources = @(
    (Join-Path $root 'core\tests\frame-allocations\viewgroup-stubs\android\graphics\Canvas.java'),
    (Join-Path $root 'core\framework-overlay\megler\SwipeRefreshTarget.java'),
    (Join-Path $root 'core\tests\frame-allocations\ViewGroupAllocationsTest.java'),
    $group
)
& $javac -source 8 -target 8 -encoding UTF-8 -cp $FrameworkClasses -d $Output @sources
if ($LASTEXITCODE -ne 0) { throw 'ViewGroup allocation test compilation failed.' }
$options = @('-XX:-DoEscapeAnalysis')
if ($Baseline) { $options += '-Dframe.allocations.baseline=true' }
& $java @options -cp "$Output;$FrameworkClasses" android.view.ViewGroupAllocationsTest
if ($LASTEXITCODE -ne 0) { throw 'ViewGroup allocation tests failed.' }

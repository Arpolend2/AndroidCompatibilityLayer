param(
    [Parameter(Mandatory = $true)][string]$Jdk,
    [Parameter(Mandatory = $true)][string]$FrameworkClasses,
    [Parameter(Mandatory = $true)][string]$Output
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$fixture = Join-Path $root 'core\tests\compose-navigation'
$fragment = Join-Path $root 'core\tests\fragment-navigation'
$javac = Join-Path $Jdk 'bin\javac.exe'
$java = Join-Path $Jdk 'bin\java.exe'
foreach ($path in @($javac, $java, $FrameworkClasses)) {
    if (-not (Test-Path -LiteralPath $path)) { throw "Missing test dependency: $path" }
}
if (Test-Path -LiteralPath $Output) { throw 'Use a new isolated test output directory.' }
$unit = Join-Path $Output 'unit'
$integration = Join-Path $Output 'integration'
New-Item -ItemType Directory -Path $unit, $integration | Out-Null
$tracker = Join-Path $root 'core\framework-overlay\megler\ComposeBackStackTracker.java'
$navigation = Join-Path $root 'core\framework-overlay\megler\ComposeNavigation.java'
$stubs = @(Get-ChildItem -LiteralPath (Join-Path $fixture 'stubs') -Filter '*.java' -Recurse |
    Select-Object -ExpandProperty FullName)
& $javac -source 8 -target 8 -d $unit @stubs $tracker $navigation (Join-Path $fixture 'ComposeNavigationTest.java')
if ($LASTEXITCODE -ne 0) { throw 'Compose navigation test compilation failed.' }
& $java -cp $unit megler.ComposeNavigationTest
if ($LASTEXITCODE -ne 0) { throw 'Navigation 3 tests failed.' }
& $java -cp $unit megler.ComposeNavigationTest nav2
if ($LASTEXITCODE -ne 0) { throw 'Navigation 2 tests failed.' }
& $java -cp $unit megler.ComposeNavigationTest store-root
if ($LASTEXITCODE -ne 0) { throw 'Store root detection tests failed.' }
& $java -cp $unit megler.ComposeNavigationTest microg-root
if ($LASTEXITCODE -ne 0) { throw 'microG root detection tests failed.' }
& $java -cp $unit megler.ComposeNavigationTest failure
if ($LASTEXITCODE -ne 0) { throw 'Compose hook failure test failed.' }

$sources = @(
    (Join-Path $fragment 'stubs\megler\AppRunner.java'),
    (Join-Path $fragment 'stubs\megler\Native.java'),
    (Join-Path $fragment 'stubs\megler\SharedMicrogWorker.java'),
    (Join-Path $fixture 'stubs\android\util\Log.java'),
    (Join-Path $fixture 'stubs\megler\Hooks.java'),
    (Join-Path $fixture 'stubs\androidx\navigation3\runtime\NavBackStack.java'),
    (Join-Path $root 'core\framework-overlay\megler\ViewRoot.java'),
    $tracker, $navigation,
    (Join-Path $fixture 'ComposeHookTestBridge.java'),
    (Join-Path $fixture 'ComposeViewRootTest.java')
)
& $javac -source 8 -target 8 -cp $FrameworkClasses -d $integration @sources
if ($LASTEXITCODE -ne 0) { throw 'Compose ViewRoot test compilation failed.' }
$classpath = "$integration;$FrameworkClasses"
$runtime = @(Get-ChildItem -LiteralPath (Join-Path $fragment 'runtime') -Filter '*.java' -Recurse |
    Select-Object -ExpandProperty FullName)
& $javac -source 8 -target 8 -cp $classpath -d $integration @runtime
if ($LASTEXITCODE -ne 0) { throw 'Compose ViewRoot runtime fixture compilation failed.' }
& $java -cp $classpath android.app.ComposeViewRootTest
if ($LASTEXITCODE -ne 0) { throw 'Compose ViewRoot integration tests failed.' }

param(
    [Parameter(Mandatory = $true)][string]$Jdk,
    [Parameter(Mandatory = $true)][string]$FrameworkClasses,
    [Parameter(Mandatory = $true)][string]$Output
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$fixture = Join-Path $root 'core\tests\fragment-navigation'
$javac = Join-Path $Jdk 'bin\javac.exe'
$java = Join-Path $Jdk 'bin\java.exe'
foreach ($path in @($javac, $java, $FrameworkClasses)) {
    if (-not (Test-Path -LiteralPath $path)) { throw "Missing test dependency: $path" }
}
if (Test-Path -LiteralPath $Output) { throw 'Use a new isolated test output directory.' }
New-Item -ItemType Directory -Path $Output | Out-Null
$classpath = "$Output;$FrameworkClasses"
$sources = @(
    (Join-Path $root 'core\framework-overlay\megler\ViewRoot.java'),
    (Join-Path $root 'core\framework\src\android\app\FragmentManager.java'),
    (Join-Path $fixture 'FragmentNavigationTest.java')
) + @(Get-ChildItem -LiteralPath (Join-Path $fixture 'stubs') -Filter '*.java' -Recurse |
    Select-Object -ExpandProperty FullName)
& $javac -source 8 -target 8 -classpath $FrameworkClasses -d $Output @sources
if ($LASTEXITCODE -ne 0) { throw 'Fragment navigation source compilation failed.' }
$runtime = @(Get-ChildItem -LiteralPath (Join-Path $fixture 'runtime') -Filter '*.java' -Recurse |
    Select-Object -ExpandProperty FullName)
# Compile runtime-only native/queue fixtures after the real classes, without replacing their compile-time API.
& $javac -source 8 -target 8 -classpath $classpath -d $Output @runtime
if ($LASTEXITCODE -ne 0) { throw 'Fragment navigation runtime fixture compilation failed.' }
& $java -classpath $classpath android.app.FragmentNavigationTest
if ($LASTEXITCODE -ne 0) { throw 'Fragment navigation tests failed.' }

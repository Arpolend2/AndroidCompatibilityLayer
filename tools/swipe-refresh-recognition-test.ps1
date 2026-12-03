param(
    [Parameter(Mandatory = $true)][string]$Jdk,
    [Parameter(Mandatory = $true)][string]$Output,
    [string]$Baseline,
    [switch]$Instrument
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$javac = Join-Path $Jdk 'bin\javac.exe'
$java = Join-Path $Jdk 'bin\java.exe'
$target = Join-Path $root 'core\framework-overlay\megler\SwipeRefreshTarget.java'
if ($Baseline) { $target = $Baseline }
foreach ($path in @($javac, $java, $target)) {
    if (-not (Test-Path -LiteralPath $path)) { throw "Missing test dependency: $path" }
}
if (Test-Path -LiteralPath $Output) { throw 'Use a new isolated test output directory.' }
New-Item -ItemType Directory -Path $Output | Out-Null
$testRoot = Join-Path $root 'core\tests\bandcamp-native-refresh'
$sources = @(Get-ChildItem (Join-Path $testRoot 'stubs') -Recurse -Filter '*.java' | ForEach-Object { $_.FullName })
$sources += Join-Path $testRoot 'SwipeRefreshRecognitionTest.java'
$sources += Join-Path $testRoot 'SwipeRefreshCacheTest.java'
$sources += Join-Path $testRoot 'UnloadableParent.java'
# javac requires a public class source file to have its class name.
if ($Baseline -or $Instrument) {
    $targetCopy = Join-Path $Output 'SwipeRefreshTarget.java'
    $content = [System.IO.File]::ReadAllText($target)
    if ($Instrument) {
        $content = $content.Replace('cls.getDeclaredFields()', 'testDeclaredFields(cls)')
        $content = $content.Replace('type.getDeclaredFields()', 'testDeclaredFields(type)')
        $content = $content.Replace('field.setAccessible(true)', 'testSetAccessible(field)')
        $content = $content.Replace('iface.getDeclaredMethods()', 'testDeclaredMethods(iface)')
        $helpers = @'
    private static long testFieldScans, testAccessCalls, testMethodScans;
    private static Method[] testDeclaredMethods(Class<?> type) {
        ++testMethodScans;
        return type.getDeclaredMethods();
    }
    private static Field[] testDeclaredFields(Class<?> type) {
        ++testFieldScans;
        return type.getDeclaredFields();
    }
    private static void testSetAccessible(Field field) {
        ++testAccessCalls;
        field.setAccessible(true);
    }
'@
        $content = $content.Replace('    private SwipeRefreshTarget() {}', "    private SwipeRefreshTarget() {}`n$helpers")
    }
    [System.IO.File]::WriteAllText($targetCopy, $content, [System.Text.UTF8Encoding]::new($false))
    $target = $targetCopy
}
$sources += $target
& $javac -source 8 -target 8 -encoding UTF-8 -d $Output @sources
if ($LASTEXITCODE -ne 0) { throw 'Swipe refresh test compilation failed.' }
$arguments = @('-XX:-DoEscapeAnalysis')
if ($Instrument) { $arguments += '-Dswipe.instrument=true' }
& $java @arguments -cp $Output SwipeRefreshCacheTest
if ($LASTEXITCODE -ne 0) { throw 'Swipe refresh class cache test failed.' }
$arguments += @('-cp', $Output, 'SwipeRefreshRecognitionTest')
if ($Baseline) { $arguments += 'baseline' }
& $java @arguments
if ($LASTEXITCODE -ne 0) { throw 'Swipe refresh recognition test failed.' }

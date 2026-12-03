param(
    [Parameter(Mandatory = $true)][string]$Jdk,
    [Parameter(Mandatory = $true)][string]$Output,
    [switch]$Baseline
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$fixture = Join-Path $root 'core\tests\frame-allocations'
$javac = Join-Path $Jdk 'bin\javac.exe'
$java = Join-Path $Jdk 'bin\java.exe'
foreach ($path in @($javac, $java)) {
    if (-not (Test-Path -LiteralPath $path)) { throw "Missing test dependency: $path" }
}
if (Test-Path -LiteralPath $Output) { throw 'Use a new isolated test output directory.' }
New-Item -ItemType Directory -Path $Output | Out-Null
$relative = @(
    'core/framework-overlay/android/view/Choreographer.java',
    'core/framework/src/android/view/MotionEvent.java',
    'core/framework/src/android/view/InputEvent.java'
)
$sources = @(Get-ChildItem -LiteralPath (Join-Path $fixture 'stubs') -Filter '*.java' -Recurse |
    Select-Object -ExpandProperty FullName)
foreach ($file in $relative) {
    if ($Baseline) {
        $content = & git -C $root show "HEAD:$file"
        if ($LASTEXITCODE -ne 0) { throw "Baseline source unavailable: $file" }
        $path = Join-Path $Output (Split-Path -Leaf $file)
        [System.IO.File]::WriteAllText($path, ($content -join "`n"), [System.Text.UTF8Encoding]::new($false))
    } else {
        $path = Join-Path $root $file.Replace('/', '\')
    }
    $sources += $path
}
$sources += Join-Path $fixture 'FrameAllocationsTest.java'
& $javac -source 8 -target 8 -encoding UTF-8 -d $Output @sources
if ($LASTEXITCODE -ne 0) { throw 'Frame allocation test compilation failed.' }
$options = @('-XX:-DoEscapeAnalysis')
if ($Baseline) { $options += '-Dframe.allocations.baseline=true' }
& $java @options -cp $Output android.view.FrameAllocationsTest
if ($LASTEXITCODE -ne 0) { throw 'Frame allocation tests failed.' }

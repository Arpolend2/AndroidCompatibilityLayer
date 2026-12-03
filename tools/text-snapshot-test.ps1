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
$sources = @(
    (Join-Path $root 'core\tests\frame-allocations\text-shaping-stubs\megler\Gfx.java'),
    (Join-Path $root 'core\tests\frame-allocations\SpannableTextSnapshotTest.java'),
    (Join-Path $root 'core\framework\src\android\text\StaticLayout.java'),
    (Join-Path $root 'core\framework-overlay\megler\TextRuns.java')
)
foreach ($name in @('SpannableStringInternal', 'SpannableStringBuilder', 'SpannableString', 'SpannedString')) {
    $relative = "core/framework/src/android/text/$name.java"
    if ($Baseline) {
        $content = & git -C $root show "HEAD:$relative"
        if ($LASTEXITCODE -ne 0) { throw "Baseline source unavailable: $relative" }
        $path = Join-Path $Output "$name.java"
        [System.IO.File]::WriteAllText($path, ($content -join "`n"), [System.Text.UTF8Encoding]::new($false))
    } else {
        $path = Join-Path $root $relative.Replace('/', '\')
    }
    $sources += $path
}
& $javac -source 8 -target 8 -encoding UTF-8 -cp $FrameworkClasses -d $Output @sources
if ($LASTEXITCODE -ne 0) { throw 'Text snapshot test compilation failed.' }
$options = @('-Djava.awt.headless=true', '-XX:-DoEscapeAnalysis')
if ($Baseline) { $options += '-Dtext.snapshot.baseline=true' }
& $java @options -cp "$Output;$FrameworkClasses" android.text.SpannableTextSnapshotTest
if ($LASTEXITCODE -ne 0) { throw 'Text snapshot test failed.' }

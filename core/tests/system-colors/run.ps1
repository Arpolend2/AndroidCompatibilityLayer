param(
    [Parameter(Mandatory = $true)][string]$Jdk,
    [Parameter(Mandatory = $true)][string]$FrameworkClasses,
    [Parameter(Mandatory = $true)][string]$Output
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
if (Test-Path -LiteralPath $Output) { throw 'Use a new isolated test output directory.' }
New-Item -ItemType Directory -Path $Output | Out-Null
$xmlStubs = Get-ChildItem (Join-Path $root 'core\framework\stubs\org\xmlpull\v1\*.java') |
    ForEach-Object { $_.FullName }
& (Join-Path $Jdk 'bin\javac.exe') -encoding UTF-8 -cp $FrameworkClasses -d $Output `
    $xmlStubs `
    (Join-Path $root 'core\tests\aurora-widget-style\stubs\megler\Native.java') `
    (Join-Path $root 'core\framework-overlay\megler\MaterialYouColors.java') `
    (Join-Path $root 'core\framework-overlay\android\content\res\Resources.java') `
    (Join-Path $root 'core\framework-overlay\android\content\res\ResourcesImpl.java') `
    (Join-Path $root 'core\framework-overlay\android\content\res\ResTable.java') `
    (Join-Path $root 'core\framework\src\android\content\res\TypedArray.java') `
    (Join-Path $root 'core\framework\src\android\content\res\XmlBlock.java') `
    (Join-Path $PSScriptRoot 'AndroidColorResourcesTest.java')
if ($LASTEXITCODE -ne 0) { throw 'Android colour resource test compilation failed.' }
& (Join-Path $Jdk 'bin\java.exe') -cp "$Output;$FrameworkClasses" `
    android.content.res.AndroidColorResourcesTest
if ($LASTEXITCODE -ne 0) { throw 'Android colour resource test failed.' }

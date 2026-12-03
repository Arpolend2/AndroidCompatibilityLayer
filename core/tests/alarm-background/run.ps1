param(
    [Parameter(Mandatory = $true)][string]$Jdk,
    [Parameter(Mandatory = $true)][string]$FrameworkClasses,
    [Parameter(Mandatory = $true)][string]$Output
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
New-Item -ItemType Directory -Force -Path $Output | Out-Null
$sources = @(
    'android\os\Looper.java', 'android\os\HandlerThread.java', 'android\os\Handler.java',
    'android\util\Log.java', 'android\app\PendingIntent.java', 'megler\AppRunner.java', 'megler\PersistentAlarms.java',
    'AlarmBackgroundTest.java'
) | ForEach-Object { Join-Path $PSScriptRoot $_ }
$sources += Join-Path $root 'core\framework\src\android\app\AlarmManager.java'
& (Join-Path $Jdk 'bin\javac.exe') -encoding UTF-8 -cp $FrameworkClasses -d $Output $sources
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$Output;$FrameworkClasses" AlarmBackgroundTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
$codecOutput = Join-Path $Output 'codec'
New-Item -ItemType Directory -Force -Path $codecOutput | Out-Null
& (Join-Path $Jdk 'bin\javac.exe') -encoding UTF-8 -cp $FrameworkClasses -d $codecOutput `
    (Join-Path $root 'core\framework-overlay\megler\PersistentIntentCodec.java') `
    (Join-Path $root 'core\framework-overlay\megler\PersistentIntent.java') `
    (Join-Path $root 'core\framework\src\android\app\PersistentAlarmStore.java') `
    (Join-Path $PSScriptRoot 'android\app\PersistentAlarmStoreTest.java') `
    (Join-Path $PSScriptRoot 'PersistentIntentCodecTest.java')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
$data = Join-Path $codecOutput 'intent.bin'
& (Join-Path $Jdk 'bin\java.exe') -cp "$codecOutput;$FrameworkClasses" PersistentIntentCodecTest write $data
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$codecOutput;$FrameworkClasses" PersistentIntentCodecTest read $data
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
$store = Join-Path $Output ([System.Guid]::NewGuid().ToString())
& (Join-Path $Jdk 'bin\java.exe') -cp "$codecOutput;$FrameworkClasses" android.app.PersistentAlarmStoreTest test $store unused
exit $LASTEXITCODE

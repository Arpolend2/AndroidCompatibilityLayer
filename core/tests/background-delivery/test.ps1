param(
    [Parameter(Mandatory=$true)][string]$Jdk,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$FrameworkClasses
)

$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $Output) { throw 'Output directory already exists.' }
New-Item -ItemType Directory -Path $Output | Out-Null
$javac = Join-Path $Jdk 'bin\javac.exe'
$java = Join-Path $Jdk 'bin\java.exe'
& $javac -nowarn -source 8 -target 8 -encoding UTF-8 -d $Output `
    "$PSScriptRoot\..\..\framework-overlay\megler\PersistentDeliveryQueue.java" `
    "$PSScriptRoot\PersistentDeliveryQueueTest.java"
if ($LASTEXITCODE -ne 0) { throw 'Background delivery test compilation failed.' }
& $java -cp $Output PersistentDeliveryQueueTest
if ($LASTEXITCODE -ne 0) { throw 'Background delivery test failed.' }
& $javac -nowarn -source 8 -target 8 -encoding UTF-8 -cp "$Output;$FrameworkClasses" -d $Output `
    "$PSScriptRoot\..\..\framework-overlay\megler\PersistentIntent.java" `
    "$PSScriptRoot\PersistentIntentTest.java"
if ($LASTEXITCODE -ne 0) { throw 'Background Intent test compilation failed.' }
& $java -cp "$Output;$FrameworkClasses" PersistentIntentTest
if ($LASTEXITCODE -ne 0) { throw 'Background Intent test failed.' }
$integration = Join-Path $Output 'integration'
New-Item -ItemType Directory -Path $integration | Out-Null
& $javac -nowarn -source 8 -target 8 -encoding UTF-8 -cp "$FrameworkClasses" -d $integration `
    "$PSScriptRoot\..\..\framework-overlay\megler\PersistentDeliveryQueue.java" `
    "$PSScriptRoot\..\..\framework-overlay\megler\PersistentIntent.java" `
    "$PSScriptRoot\..\..\framework-overlay\megler\PersistentAlarms.java" `
    "$PSScriptRoot\..\..\framework-overlay\android\app\PendingIntent.java" `
    "$PSScriptRoot\..\..\framework\src\android\app\AlarmManager.java" `
    "$PSScriptRoot\..\alarm-background\android\os\Looper.java" `
    "$PSScriptRoot\..\alarm-background\android\os\Handler.java" `
    "$PSScriptRoot\..\alarm-background\android\os\HandlerThread.java" `
    "$PSScriptRoot\..\alarm-background\android\util\Log.java" `
    "$PSScriptRoot\..\alarm-background\megler\AppRunner.java" `
    "$PSScriptRoot\integration\megler\ContextImpl.java" `
    "$PSScriptRoot\integration\megler\Native.java" `
    "$PSScriptRoot\integration\megler\Broadcasts.java" `
    "$PSScriptRoot\integration\megler\Services.java" `
    "$PSScriptRoot\integration\megler\StandaloneBackgroundDelivery.java" `
    "$PSScriptRoot\PersistentAlarmIntegrationTest.java" `
    "$PSScriptRoot\BackgroundAlarmWakeBoundaryTest.java"
if ($LASTEXITCODE -ne 0) { throw 'Background alarm integration compilation failed.' }
$data = Join-Path $Output 'integration-data'
New-Item -ItemType Directory -Path $data | Out-Null
foreach ($step in @('write', 'retry', 'write', 'update', 'replace', 'cancel', 'nearest')) {
    & $java -cp "$integration;$FrameworkClasses" PersistentAlarmIntegrationTest $step $data
    if ($LASTEXITCODE -ne 0) { throw "Background alarm integration failed: $step" }
}
$boundaryData = Join-Path $Output 'boundary-data'
New-Item -ItemType Directory -Path $boundaryData | Out-Null
& $java -cp "$integration;$FrameworkClasses" megler.BackgroundAlarmWakeBoundaryTest $boundaryData
if ($LASTEXITCODE -ne 0) { throw 'Background alarm early-wake boundary test failed.' }
$fcm = Join-Path $Output 'fcm'
New-Item -ItemType Directory -Path $fcm | Out-Null
& $javac -nowarn -source 8 -target 8 -encoding UTF-8 -cp $FrameworkClasses -d $fcm `
    "$PSScriptRoot\..\..\framework-overlay\megler\PersistentDeliveryQueue.java" `
    "$PSScriptRoot\..\..\framework-overlay\megler\PersistentIntent.java" `
    "$PSScriptRoot\..\..\framework-overlay\megler\SharedMicrogPendingDeliveries.java" `
    "$PSScriptRoot\..\..\framework-overlay\megler\SharedMicrogGeocoder.java" `
    "$PSScriptRoot\..\..\framework-overlay\megler\SharedMicrogSignIn.java" `
    "$PSScriptRoot\..\..\framework-overlay\megler\SharedMicrogConnections.java" `
    "$PSScriptRoot\..\..\framework-overlay\megler\SharedMicrogServiceRouter.java" `
    "$PSScriptRoot\..\..\framework-overlay\megler\SharedMicrogClientRouter.java" `
    "$PSScriptRoot\..\..\framework-overlay\megler\Broadcasts.java" `
    "$PSScriptRoot\fcm\android\os\Looper.java" `
    "$PSScriptRoot\..\alarm-background\android\os\Handler.java" `
    "$PSScriptRoot\..\alarm-background\android\util\Log.java" `
    "$PSScriptRoot\..\microg-binder-boundary\android\os\Process.java" `
    "$PSScriptRoot\fcm\megler\Native.java" `
    "$PSScriptRoot\..\..\framework\stubs\android\system\Os.java" `
    "$PSScriptRoot\..\..\framework\stubs\android\system\ErrnoException.java" `
    "$PSScriptRoot\fcm\megler\AppRunner.java" `
    "$PSScriptRoot\SharedMicrogPendingDeliveryTest.java"
if ($LASTEXITCODE -ne 0) { throw 'Pending FCM compilation failed.' }
foreach ($step in @('write', 'read', 'routes', 'owner', 'completion')) {
    $data = Join-Path $Output ('fcm-data-' + $(if ($step -eq 'read') { 'write' } else { $step }))
    & $java -cp "$fcm;$FrameworkClasses" megler.SharedMicrogPendingDeliveryTest $step $data
    if ($LASTEXITCODE -ne 0) { throw "Pending FCM integration failed: $step" }
}

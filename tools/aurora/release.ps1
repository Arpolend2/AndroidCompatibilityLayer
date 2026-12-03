param(
    [Parameter(Mandatory = $true)][string]$RpmPath,
    [Parameter(Mandatory = $true)][string]$EnvFile,
    [Parameter(Mandatory = $true)][string]$VersionRelease,
    [string]$Device = ('KVADRA_T (ARM 64' + [char]0x0431 + [char]0x0438 + [char]0x0442 + ')'),
    [string]$DeviceHost = 'defaultuser@192.168.1.131',
    [string]$SshKey = "$env:USERPROFILE\.ssh\qtc_id",
    [string]$Sfdk = 'C:\AuroraOS\bin\sfdk.exe',
    [string]$Image = 'aurora-build-tools:5.2.1.200',
    [switch]$AlreadySigned,
    [switch]$Deploy,
    [switch]$DryRun
)

$ErrorActionPreference = 'Stop'
if ($VersionRelease -notmatch '^[A-Za-z0-9._+-]+$') {
    throw 'Invalid version-release.'
}
$rpm = (Resolve-Path -LiteralPath $RpmPath).Path
$envPath = (Resolve-Path -LiteralPath $EnvFile).Path
$rpmDir = Split-Path -Parent $rpm
if ((Split-Path -Leaf $rpmDir) -ne 'RPMS') { throw 'RPM must be in an RPMS directory.' }
$workDir = Split-Path -Parent $rpmDir
$rpmName = Split-Path -Leaf $rpm
$expected = "ru.androidcompatibilitylayer.appmanager-$VersionRelease.aarch64.rpm"
if ($rpmName -ne $expected) { throw 'RPM filename does not match the requested version and architecture.' }
$rpms = @(Get-ChildItem -LiteralPath $rpmDir -Filter '*.rpm' -File)
if ($rpms.Count -ne 1) { throw 'Signing requires exactly one RPM in the RPMS directory.' }

if ($DryRun) {
    Write-Output 'Dry run: sign, verify RPM metadata and required files, verify signature; deploy only with -Deploy.'
    exit 0
}

function Run-Docker {
    param([string]$Program, [string[]]$Arguments, [switch]$SigningEnvironment)
    $args = @('run', '--rm', '--network', 'none')
    if ($SigningEnvironment) { $args += @('--env-file', $envPath) }
    $args += @('-v', "${workDir}:/work", '-w', '/work', '--entrypoint', $Program, $Image)
    $args += $Arguments
    & docker @args
    if ($LASTEXITCODE -ne 0) { throw "Docker step failed with exit code $LASTEXITCODE." }
}

$timer = [System.Diagnostics.Stopwatch]::StartNew()
if (-not $AlreadySigned) {
    Run-Docker 'apptool' @('sign') -SigningEnvironment
    Write-Output ("Release timing: sign={0:N1}s" -f $timer.Elapsed.TotalSeconds)
}
$timer.Restart()
$containerRpm = "/work/RPMS/$rpmName"
$metadata = @(Run-Docker 'rpm' @('-qp', '--qf', '%{NAME}|%{VERSION}-%{RELEASE}|%{ARCH}', $containerRpm))
if (($metadata -join "`n").Trim() -ne "ru.androidcompatibilitylayer.appmanager|$VersionRelease|aarch64") {
    throw 'RPM metadata does not match the requested version and architecture.'
}
$files = @(Run-Docker 'rpm' @('-qpl', $containerRpm))
$required = @(
    '/usr/bin/ru.androidcompatibilitylayer.appmanager',
    '/usr/share/ru.androidcompatibilitylayer.appmanager/ru.androidcompatibilitylayer.appmanager.runtime',
    '/usr/share/common/ru.androidcompatibilitylayer/appmanager/android-runtime/.standalone-abi',
    '/usr/share/common/ru.androidcompatibilitylayer/appmanager/android-runtime/framework/megler-framework.dex',
    '/usr/share/common/ru.androidcompatibilitylayer/appmanager/android-runtime/framework/megler-framework-classes2.dex',
    '/usr/share/common/ru.androidcompatibilitylayer/appmanager/android-runtime/framework/megler-stubs.txt'
)
foreach ($file in $required) {
    if ($files -notcontains $file) { throw "RPM is missing required file: $file" }
}
Run-Docker 'rpmsign-external' @('verify', $containerRpm) -SigningEnvironment
Write-Output ("Release timing: verify={0:N1}s" -f $timer.Elapsed.TotalSeconds)
Write-Output 'RPM metadata, required files and signature verified.'

if (-not $Deploy) {
    Write-Output 'Deploy was not requested; device unchanged.'
    exit 0
}
function Read-Device {
    param([string]$Command)
    $result = @(& ssh -o BatchMode=yes -o ConnectTimeout=5 -i $SshKey $DeviceHost $Command)
    if ($LASTEXITCODE -ne 0) { throw "Device query failed with exit code $LASTEXITCODE." }
    return ($result -join "`n")
}
$timer.Restart()
& $Sfdk --no-session -c "device=$Device" deploy --sdk --keepUserData -- $rpm
if ($LASTEXITCODE -ne 0) { throw "Deploy failed with exit code $LASTEXITCODE." }
Write-Output ("Release timing: deploy={0:N1}s" -f $timer.Elapsed.TotalSeconds)
$current = Read-Device 'readlink /opt/app/ru.androidcompatibilitylayer.appmanager/current'
$currentVersion = ($current.Trim().TrimEnd('/') -split '[/\\]')[-1]
if ($currentVersion -eq $VersionRelease) {
    Write-Output "Installed ACL $VersionRelease."
} else {
    $next = Read-Device 'readlink /opt/app/ru.androidcompatibilitylayer.appmanager/next'
    $upgrade = Read-Device 'if test -f /opt/app/ru.androidcompatibilitylayer.appmanager/.upgrade; then printf pending; else printf none; fi'
    $nextVersion = ($next.Trim().TrimEnd('/') -split '[/\\]')[-1]
    if ($nextVersion -ne $VersionRelease -or $upgrade.Trim() -ne 'pending') {
        throw 'Installed or staged version does not match the requested version.'
    }
    Write-Output "Staged ACL $VersionRelease; activation is pending."
}

# phone-update-list.ps1: the testers' list of apps Megler updates by itself after a Megler update, written to the phone
# over MTP (USB alone, no Device Portal): Phone\Pictures\Megler\diag\update-after.txt, one Android package per line
# (app/Megler/shell/AfterUpdate.h; shell/PicturesDiag.cpp reads it at Megler's start).
#
# At the first start of a new Megler, a phone with the list updates by itself only the outdated apps it names; every other
# app stays outdated in the Library until Update All or its own Update (unless Megler's Settings, After a Megler Update,
# say Update All Apps). Write the list BEFORE copying the new Megler's appx to Pictures\Megler: Megler reads it once, at
# its start, and decides once for each version.
#
#   powershell -File tools/phone-update-list.ps1 com.instagram.lite org.telegram.messenger   # the list is these two
#   powershell -File tools/phone-update-list.ps1 -From apps.txt                              # ... the packages of a file
#   powershell -File tools/phone-update-list.ps1 -Add com.spotify.music                      # one more on the phone's list
#   powershell -File tools/phone-update-list.ps1 -Show                                       # what the phone's list says
#   powershell -File tools/phone-update-list.ps1 -Clear                                      # no list: all apps again
#   ... -Device 'Windows phone'                                                              # the Lumia 650 (default: HP Elite x3)
#
# An empty list (-Empty) is a list that names nothing: no app is updated by itself. -Clear takes the list away, and Megler
# goes back to updating all apps (when Settings choose nothing). Exit codes: 0 done, 1 no phone or no Pictures, 2 a bad
# package name, 3 the copy failed or came back different.
param(
    [Parameter(Position = 0, ValueFromRemainingArguments = $true)][string[]]$Packages = @(),
    [string]$From,
    [switch]$Add,
    [switch]$Show,
    [switch]$Clear,
    [switch]$Empty,
    [string]$Device = 'HP Elite x3'
)
$ErrorActionPreference = 'Stop'
$name = 'update-after.txt'
$packageRe = '^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)+$'

# The packages a list's text names, as Megler reads it (shell/AfterUpdate.h, parseList): '#' to the end of a line is a
# comment, blank lines and spaces are passed over.
function Get-ListPackages([string]$text) {
    $out = @()
    foreach ($line in ($text -split "`n")) {
        $l = ($line -replace '#.*$', '').Trim()
        if ($l -eq '') { continue }
        if ($l -notmatch $packageRe) { Write-Output "  (passed over, not a package name: $l)" | Out-Host; continue }
        $out += $l
    }
    return @($out | Sort-Object -Unique)
}

$shell = New-Object -ComObject Shell.Application
$dev = $shell.Namespace(17).Items() | Where-Object { $_.Name -eq $Device } | Select-Object -First 1
if (-not $dev) { "no $Device over MTP"; exit 1 }
$storage = $dev.GetFolder.Items() | Where-Object { $_.Name -eq 'Phone' } | Select-Object -First 1
if (-not $storage) { "no Phone storage on $Device"; exit 1 }
$pictures = $storage.GetFolder.Items() | Where-Object { $_.Name -eq 'Pictures' } | Select-Object -First 1
if (-not $pictures) { "no Pictures on $Device"; exit 1 }

function Get-Child($folder, [string]$child, [bool]$make) {
    $it = $folder.Items() | Where-Object { $_.Name -eq $child } | Select-Object -First 1
    if (-not $it -and $make) {
        $folder.NewFolder($child)
        for ($k = 0; $k -lt 10 -and -not $it; $k++) {
            Start-Sleep -Seconds 1
            $it = $folder.Items() | Where-Object { $_.Name -eq $child } | Select-Object -First 1
        }
    }
    return $it
}

$needFolder = -not ($Show -or $Clear)
$megler = Get-Child $pictures.GetFolder 'Megler' $needFolder
$diag = if ($megler) { Get-Child $megler.GetFolder 'diag' $needFolder } else { $null }
if (-not $diag -and $needFolder) { "Pictures\Megler\diag could not be made on $Device"; exit 1 }

# The phone's list copied back to this PC and read: its text, or $null when there is none.
function Read-PhoneList {
    if (-not $diag) { return $null }
    $it = $diag.GetFolder.Items() | Where-Object { $_.Name -eq $name } | Select-Object -First 1
    if (-not $it) { return $null }
    $back = Join-Path $env:TEMP ('megler-list-back-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $back | Out-Null
    try {
        $shell.Namespace($back).CopyHere($it, 4 + 16 + 1024)
        $path = Join-Path $back $name
        for ($k = 0; $k -lt 30 -and -not (Test-Path $path); $k++) { Start-Sleep -Seconds 1 }
        if (-not (Test-Path $path)) { return '' }
        Start-Sleep -Milliseconds 500
        return [System.IO.File]::ReadAllText($path)
    } finally {
        Remove-Item -Recurse -Force $back -ErrorAction SilentlyContinue
    }
}

# The phone's list taken away: moved into a folder of this PC's and deleted there, as tools' mtp-prune.ps1 does (the shell's
# delete over MTP asks on the PC's screen first). MTP writes no file over another, so a new list goes this way first.
function Remove-PhoneList {
    if (-not $diag) { return $true }
    $it = $diag.GetFolder.Items() | Where-Object { $_.Name -eq $name } | Select-Object -First 1
    if (-not $it) { return $true }
    $tmp = Join-Path $env:TEMP ('megler-list-old-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $tmp | Out-Null
    $shell.Namespace($tmp).MoveHere($it, 4 + 16 + 1024)
    $deadline = (Get-Date).AddSeconds(60)
    do {
        Start-Sleep -Seconds 1
        $still = $diag.GetFolder.Items() | Where-Object { $_.Name -eq $name } | Select-Object -First 1
    } while ($still -and (Get-Date) -lt $deadline)
    Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
    return -not $still
}

if ($Show) {
    $text = Read-PhoneList
    if ($null -eq $text) { "no Pictures\Megler\diag\$name on ${Device}: Megler updates all apps after an update (unless Settings say otherwise)"; exit 0 }
    $list = Get-ListPackages $text
    "Pictures\Megler\diag\$name on $Device names $($list.Count) apps:"
    $list | ForEach-Object { "  $_" }
    exit 0
}

if ($Clear) {
    if (Remove-PhoneList) { "no list on $Device now: Megler updates all apps after an update (unless Settings say otherwise)"; exit 0 }
    "the list on $Device could not be taken away"; exit 3
}

$want = @()
foreach ($p in $Packages) { $want += ($p -split '[,\s]+' | Where-Object { $_ -ne '' }) }
if ($From) { $want += Get-ListPackages ([System.IO.File]::ReadAllText((Resolve-Path $From))) }
$bad = @($want | Where-Object { $_ -notmatch $packageRe })
if ($bad.Count) { "not Android package names: $($bad -join ', ')"; exit 2 }
if ($Add) {
    $had = Read-PhoneList
    if ($null -ne $had) { $want += Get-ListPackages $had }
}
$want = @($want | Sort-Object -Unique)
if (-not $want.Count -and -not $Empty) { "no packages given (use -Empty for a list that names none, -Clear to take the list away)"; exit 2 }

$text = "# Megler: the apps updated by themselves after a Megler update (tools/phone-update-list.ps1, $(Get-Date -Format 'yyyy-MM-dd HH:mm'))`r`n"
foreach ($p in $want) { $text += "$p`r`n" }
$src = Join-Path $env:TEMP ('megler-list-new-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $src | Out-Null
try {
    $file = Join-Path $src $name
    [System.IO.File]::WriteAllText($file, $text, (New-Object System.Text.UTF8Encoding($false)))
    if (-not (Remove-PhoneList)) { "the old list on $Device could not be taken away"; exit 3 }
    $diag.GetFolder.CopyHere($file, 4 + 16 + 1024)
    $deadline = (Get-Date).AddSeconds(60)
    do {
        Start-Sleep -Seconds 1
        $it = $diag.GetFolder.Items() | Where-Object { $_.Name -eq $name } | Select-Object -First 1
    } while (-not $it -and (Get-Date) -lt $deadline)
    if (-not $it) { "the list was not copied to $Device"; exit 3 }
    $back = Read-PhoneList
    $got = if ($null -eq $back) { @() } else { @(Get-ListPackages $back) }
    if (($got -join ',') -ne ($want -join ',')) { "the phone's list came back different: $($got -join ', ')"; exit 3 }
    "Pictures\Megler\diag\$name on $Device names $($want.Count) apps, checked: $($want -join ', ')"
    exit 0
} finally {
    Remove-Item -Recurse -Force $src -ErrorAction SilentlyContinue
}

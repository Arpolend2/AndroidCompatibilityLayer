param(
    [string]$WorkRoot,
    [string]$Image = 'aurora-build-tools:5.2.1.200'
)

$ErrorActionPreference = 'Stop'
$source = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if (-not $WorkRoot) { $WorkRoot = Join-Path $source 'build\aurora-cached-rpm' }
New-Item -ItemType Directory -Force -Path $WorkRoot | Out-Null
$root = (Resolve-Path -LiteralPath $WorkRoot).Path
$lock = [System.IO.File]::Open((Join-Path $root '.build.lock'),
    [System.IO.FileMode]::OpenOrCreate, [System.IO.FileAccess]::ReadWrite,
    [System.IO.FileShare]::None)
try {
    $spec = Join-Path $source 'rpm\ru.androidcompatibilitylayer.appmanager.spec'
    $specHash = (Get-FileHash -LiteralPath $spec -Algorithm SHA256).Hash
    $specText = Get-Content -LiteralPath $spec -Raw
    $version = [regex]::Match($specText, '(?m)^Version:\s*([0-9][A-Za-z0-9._+~^]*)\s*$')
    $release = [regex]::Match($specText, '(?m)^Release:\s*([0-9][A-Za-z0-9._+~^]*)\s*$')
    if (-not $version.Success -or -not $release.Success) { throw 'Invalid RPM version or release.' }
    $expected = "ru.androidcompatibilitylayer.appmanager-$($version.Groups[1].Value)-$($release.Groups[1].Value).aarch64.rpm"
    $work = Join-Path $root 'work'
    New-Item -ItemType Directory -Force -Path $work | Out-Null
    $work = (Resolve-Path -LiteralPath $work).Path
    $marker = Join-Path $work '.acl-cached-build'
    if (-not (Test-Path -LiteralPath $marker)) {
        if (@(Get-ChildItem -LiteralPath $work -Force).Count -ne 0) {
            throw "Build directory is not empty or owned by this script: $work"
        }
        Set-Content -LiteralPath $marker -Value 'acl-cached-rpm-v1' -Encoding ASCII
    } elseif ((Get-Content -LiteralPath $marker -Raw).Trim() -ne 'acl-cached-rpm-v1') {
        throw "Unrecognized build directory marker: $marker"
    }

    foreach ($name in @('RPMS', 'installroot')) {
        $path = Join-Path $work $name
        if (Test-Path -LiteralPath $path) {
            throw "Refusing to overwrite previous build output: $path"
        }
    }
    $tool = Join-Path $source '.prebuilt-cache\tools\ccache-4.14.4\ccache-4.14.4-linux-x86_64-musl-static\ccache'
    if (-not (Test-Path -LiteralPath $tool -PathType Leaf)) {
        throw "ccache is missing: $tool. See tools\aurora\README.md."
    }
    $helper = Join-Path $source 'tools\native-store-helper'
    $helperApk = Join-Path $helper 'app\build\outputs\apk\release\app-release-unsigned.apk'
    if (-not (Test-Path -LiteralPath $helperApk -PathType Leaf)) {
        throw "Native Store helper APK is missing: $helperApk"
    }
    $helperInputs = @(
        Get-Item -LiteralPath (Join-Path $helper 'settings.gradle.kts'),
            (Join-Path $helper 'build.gradle.kts'), (Join-Path $helper 'app\build.gradle.kts')
        Get-ChildItem -LiteralPath (Join-Path $helper 'app\src') -Recurse -File
    )
    $apkTime = (Get-Item -LiteralPath $helperApk).LastWriteTimeUtc
    $newerInput = $helperInputs | Where-Object { $_.LastWriteTimeUtc -gt $apkTime } | Select-Object -First 1
    if ($newerInput) { throw "Native Store helper APK is older than its input: $($newerInput.FullName)" }
    Copy-Item -LiteralPath $helperApk -Destination (Join-Path $work 'native-store-helper.apk') -Force

    $command = 'set -e; printf ''%s\n'' ''%_smp_mflags -j6'' ''%_smp_build_ncpus 6'' > /tmp/.rpmmacros; test "$(HOME=/tmp rpm --eval ''%{_smp_mflags}'')" = -j6; export PATH=/src/.prebuilt-cache/tools/ccache-4.14.4/ccache-4.14.4-linux-x86_64-musl-static:$PATH; export CCACHE_DIR=/src/.prebuilt-cache/ccache; exec apptool build --arm64 --nosign --novalidate --srcdir /src'
    $encoded = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($command))
    & docker run --rm --network none --mount "type=bind,source=$source,target=/src" `
        --mount "type=bind,source=$work,target=/out" -w /out --entrypoint bash $Image -c "echo $encoded | base64 -d | bash"
    if ($LASTEXITCODE -ne 0) { throw "RPM build failed with exit code $LASTEXITCODE." }
    $rpms = Join-Path $work 'RPMS'
    $packages = @(Get-ChildItem -LiteralPath $rpms -Filter '*.rpm' -File)
    if ($packages.Count -ne 1) { throw "Expected one RPM in $rpms, found $($packages.Count)." }
    if ($packages[0].Name -ne $expected) { throw "Unexpected RPM name: $($packages[0].Name)" }
    if ((Get-FileHash -LiteralPath $spec -Algorithm SHA256).Hash -ne $specHash) {
        throw 'RPM spec changed during the build; the result must be inspected.'
    }
    $metadata = & docker run --rm --network none --mount "type=bind,source=$work,target=/out" `
        --entrypoint rpm $Image -qp --qf '%{NAME}|%{VERSION}-%{RELEASE}|%{ARCH}' "/out/RPMS/$expected"
    if ($LASTEXITCODE -ne 0 -or ($metadata -join '').Trim() -ne
        "ru.androidcompatibilitylayer.appmanager|$($version.Groups[1].Value)-$($release.Groups[1].Value)|aarch64") {
        throw 'RPM metadata does not match the requested version, release and architecture.'
    }
    $result = Join-Path $root ('results\' + [DateTime]::UtcNow.ToString('yyyyMMddTHHmmssZ') + '-' + [Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $result | Out-Null
    Move-Item -LiteralPath $rpms -Destination (Join-Path $result 'RPMS')
    Write-Output "Unsigned, unvalidated RPM: $(Join-Path (Join-Path $result 'RPMS') $packages[0].Name)"
} finally {
    $lock.Dispose()
}

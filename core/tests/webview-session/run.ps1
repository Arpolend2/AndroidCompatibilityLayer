param(
    [Parameter(Mandatory = $true)][string]$Jdk,
    [Parameter(Mandatory = $true)][string]$FrameworkClasses
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
$out = Join-Path ([IO.Path]::GetTempPath()) ('acl-webview-' + [Guid]::NewGuid().ToString('N'))
$unit = Join-Path $out 'session'
$api = Join-Path $out 'provider'
New-Item -ItemType Directory -Path $unit, $api | Out-Null
try {
    $overlay = Join-Path $root 'core\framework-overlay'
    $src = Join-Path $root 'core\framework\src'
    $shared = @((Join-Path $overlay 'megler\AuroraWebViewSession.java'),
                (Join-Path $overlay 'megler\AuroraWebViewProfile.java'),
                (Join-Path $overlay 'megler\UiActions.java'), (Join-Path $overlay 'megler\HeldTouch.java'),
                (Join-Path $overlay 'megler\NativeUi.java'),
                (Join-Path $src 'android\view\MotionEvent.java'))
    $shared += (Get-ChildItem (Join-Path $src 'org\json\*.java')).FullName
    $doubles = (Get-ChildItem (Join-Path $root 'core\tests\ui-actions') -Recurse -Filter *.java).FullName
    $javac = Join-Path $Jdk 'bin\javac.exe'
    $java = Join-Path $Jdk 'bin\java.exe'
    & $javac -source 8 -target 8 -encoding UTF-8 -cp $FrameworkClasses -d $unit @shared @doubles `
        (Join-Path $overlay 'android\webkit\ValueCallback.java') (Join-Path $PSScriptRoot 'AuroraWebViewSessionTest.java')
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    foreach ($test in 'megler.UiActionsTest', 'megler.AuroraWebViewSessionTest') {
        & $java -cp "$unit;$FrameworkClasses" $test
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    $sources = @('android\view\View', 'android\webkit\WebView', 'android\webkit\WebViewProvider',
        'android\webkit\AuroraWebViewProvider', 'android\webkit\AuroraWebViewInputConnection',
        'android\webkit\AuroraWebSettings', 'android\webkit\WebViewFactory',
        'android\webkit\AuroraWebViewFactoryProvider', 'android\webkit\AuroraSupportLib',
        'org\chromium\support_lib_glue\SupportLibReflectionUtil', 'android\webkit\AuroraCookieManager',
        'android\webkit\CookieManager', 'android\webkit\WebViewFactoryProvider',
        'megler\NativeCompatAppBar', 'megler\NativeComposeAppBar',
        'megler\NativeComposeTextOverlay', 'megler\NativeTextOverlay', 'megler\InputMethods',
        'megler\NativeUiIcon', 'megler\NativeTextSession', 'megler\ComposeSemanticControls',
        'android\content\res\AuroraThemeIcons',
        'megler\SystemThemeIcons', 'android\widget\ListPopupWindow') | ForEach-Object { Join-Path $overlay "$_.java" }
    $sources += @('android\widget\AuroraSurfaceStyle', 'android\widget\Toolbar', 'android\widget\PopupMenu',
        'megler\MenuImpl', 'megler\Gfx', 'android\view\inputmethod\BaseInputConnection',
        'android\graphics\drawable\VectorDrawable') | ForEach-Object { Join-Path $src "$_.java" }
    & $javac -source 8 -target 8 -encoding UTF-8 -cp $FrameworkClasses -d $api @shared @sources `
        (Join-Path $root 'core\tests\aurora-widget-style\stubs\megler\Native.java') `
        (Join-Path $PSScriptRoot 'scope-host\android\app\ActivityThread.java') `
        (Join-Path $PSScriptRoot 'org\chromium\support_lib_boundary\WebMessageListenerBoundaryInterface.java') `
        (Join-Path $PSScriptRoot 'AuroraWebViewProviderTest.java') `
        (Join-Path $PSScriptRoot 'WebViewSceneMarkerTest.java')
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $javac -source 8 -target 8 -d $api (Join-Path $root 'core\tests\aurora-widget-style\stubs\megler\Gfx.java')
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $java -cp "$api;$FrameworkClasses" android.graphics.WebViewSceneMarkerTest
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $java -cp "$api;$FrameworkClasses" android.webkit.AuroraWebViewProviderTest
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    $scope = Join-Path $out 'scope'
    & $javac -source 8 -target 8 -d $scope -cp "$api;$FrameworkClasses" `
        (Join-Path $PSScriptRoot 'scope-host\android\app\ActivityThread.java') `
        (Join-Path $PSScriptRoot 'WebViewScopeTest.java')
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $java -cp "$scope;$api;$FrameworkClasses" android.webkit.WebViewScopeTest
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
} finally {
    Remove-Item -LiteralPath $out -Recurse
}

param(
    [Parameter(Mandatory = $true)][string]$Jdk,
    [Parameter(Mandatory = $true)][string]$FrameworkClasses,
    [Parameter(Mandatory = $true)][string]$Output
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
$widget = Join-Path $root 'core\framework-overlay\android\widget'
New-Item -ItemType Directory -Force $Output | Out-Null
$xmlStubs = Get-ChildItem (Join-Path $root 'core\framework\stubs\org\xmlpull\v1\*.java') | ForEach-Object { $_.FullName }
$webViewSources = @('WebView', 'WebViewProvider', 'AuroraWebViewProvider', 'AuroraWebViewInputConnection',
    'AuroraWebSettings', 'WebViewFactory', 'AuroraWebViewFactoryProvider', 'AuroraCookieManager',
    'CookieManager', 'WebViewFactoryProvider', 'AuroraSupportLib') | ForEach-Object {
        Join-Path $root "core\framework-overlay\android\webkit\$_.java"
    }
& (Join-Path $Jdk 'bin\javac.exe') -source 8 -target 8 -encoding UTF-8 -cp "$Output;$FrameworkClasses" -d $Output `
    $xmlStubs @webViewSources (Join-Path $PSScriptRoot 'stubs\megler\Native.java') `
    (Join-Path $root 'core\framework\src\megler\Gfx.java') `
    (Join-Path $root 'core\framework\src\android\content\res\TypedArray.java') `
    (Join-Path $root 'core\framework\src\android\content\res\XmlBlock.java') `
    (Join-Path $root 'core\framework\src\android\app\Dialog.java') `
    (Join-Path $root 'core\framework\src\android\app\MeglerNativeAlert.java') `
    (Join-Path $root 'core\framework\src\android\app\MeglerComposeAlert.java') `
    (Join-Path $root 'core\framework\src\android\app\AlertDialog.java') `
    (Join-Path $root 'core\framework\src\android\app\DatePickerDialog.java') `
    (Join-Path $root 'core\framework\src\android\app\TimePickerDialog.java') `
    (Join-Path $root 'core\framework\src\android\app\ProgressDialog.java') `
    (Join-Path $root 'core\framework-overlay\megler\UiActions.java') `
    (Join-Path $root 'core\framework-overlay\megler\NativeUi.java') `
    (Join-Path $root 'core\framework-overlay\megler\AuroraWebViewSession.java') `
    (Join-Path $root 'core\framework-overlay\megler\AuroraWebViewProfile.java') `
    (Join-Path $root 'core\framework-overlay\megler\NativeCompatAppBar.java') `
    (Join-Path $root 'core\framework-overlay\megler\NativeComposeAppBar.java') `
    (Join-Path $root 'core\framework-overlay\megler\HeldTouch.java') `
    (Join-Path $root 'core\framework-overlay\megler\ComposeMenu.java') `
    (Join-Path $PSScriptRoot 'ComposeMenuTest.java') `
    (Join-Path $root 'core\framework-overlay\megler\NativeSceneSemantics.java') `
    (Join-Path $root 'core\framework-overlay\megler\SwipeRefreshTarget.java') `
    (Join-Path $root 'core\framework-overlay\megler\NativeUiIcon.java') `
    (Join-Path $root 'core\framework-overlay\megler\NativeTextSession.java') `
    (Join-Path $root 'core\framework-overlay\megler\NativeTextOverlay.java') `
    (Join-Path $root 'core\framework-overlay\megler\NativeComposeTextOverlay.java') `
    (Join-Path $root 'core\framework-overlay\android\view\textclassifier\TextClassifier.java') `
    (Join-Path $root 'core\framework-overlay\android\view\textclassifier\TextSelection.java') `
    (Join-Path $root 'core\framework-overlay\android\view\textclassifier\TextClassificationManager.java') `
    (Join-Path $PSScriptRoot 'TextClassifierFallbackTest.java') `
    (Join-Path $root 'core\framework-overlay\megler\InputMethods.java') `
    (Join-Path $root 'core\framework\src\android\view\inputmethod\BaseInputConnection.java') `
    (Join-Path $root 'core\framework\src\android\view\inputmethod\InputMethodManager.java') `
    (Join-Path $root 'core\framework\src\android\text\Layout.java') `
    (Join-Path $root 'core\framework\src\android\text\StaticLayout.java') `
    (Join-Path $PSScriptRoot 'NativeTextSessionTest.java') `
    (Join-Path $root 'core\framework-overlay\android\view\View.java') `
    (Join-Path $root 'core\framework-overlay\megler\AppUiProfile.java') `
    (Join-Path $PSScriptRoot 'stubs\ru\fourpda\client\Widgets.java') `
    (Join-Path $PSScriptRoot 'AppUiProfileTest.java') `
    (Join-Path $root 'core\framework-overlay\android\widget\TextView.java') `
    (Join-Path $root 'core\framework\src\android\graphics\drawable\Drawable.java') `
    (Join-Path $root 'core\framework-overlay\megler\ResInflate.java') `
    (Join-Path $root 'core\framework\src\android\graphics\drawable\VectorDrawable.java') `
    (Join-Path $root 'core\framework-overlay\megler\SystemThemeIcons.java') `
    (Join-Path $root 'core\framework-overlay\android\content\res\AuroraThemeIcons.java') `
    (Join-Path $root 'core\framework-overlay\android\content\res\Resources.java') `
    (Join-Path $root 'core\framework-overlay\android\content\res\ResourcesImpl.java') `
    (Join-Path $root 'core\framework-overlay\megler\MaterialYouColors.java') `
    (Join-Path $widget 'AuroraControlStyle.java') `
    (Join-Path $root 'core\framework\src\android\widget\AuroraSurfaceStyle.java') `
    (Join-Path $root 'core\framework\src\android\widget\PopupWindow.java') `
    (Join-Path $root 'core\framework-overlay\android\widget\ListPopupWindow.java') `
    (Join-Path $root 'core\framework\src\megler\MenuImpl.java') `
    (Join-Path $root 'core\framework\src\android\widget\PopupMenu.java') `
    (Join-Path $root 'core\framework\src\android\widget\Toolbar.java') `
    (Join-Path $root 'core\framework\src\megler\SimpleActionBar.java') `
    (Join-Path $PSScriptRoot 'ActionBarHostTest.java') `
    (Join-Path $root 'core\framework\src\android\widget\Toast.java') `
    (Join-Path $PSScriptRoot 'AuroraSurfaceStyleTest.java') `
    (Join-Path $PSScriptRoot 'ContextMenuTest.java') `
    (Join-Path $root 'core\framework\src\android\widget\CompoundButton.java') (Join-Path $widget 'Switch.java') `
    (Join-Path $widget 'ProgressBar.java') (Join-Path $root 'core\framework\src\android\widget\AbsSeekBar.java') `
    (Join-Path $root 'core\framework\src\android\widget\SeekBar.java') (Join-Path $PSScriptRoot 'AuroraControlStyleTest.java') `
    (Join-Path $root 'core\framework\src\android\widget\Button.java') (Join-Path $root 'core\framework\src\android\widget\EditText.java') `
    (Join-Path $root 'core\framework\src\android\widget\ImageView.java') (Join-Path $root 'core\framework\src\android\widget\ImageButton.java') `
    (Join-Path $root 'core\framework\src\android\widget\ToggleButton.java') `
    (Join-Path $root 'core\framework\src\android\widget\SearchView.java') `
    (Join-Path $root 'core\framework\src\android\widget\TabWidget.java') `
    (Join-Path $root 'core\framework\src\android\widget\AutoCompleteTextView.java') (Join-Path $root 'core\framework\src\android\widget\MultiAutoCompleteTextView.java') `
    (Join-Path $root 'core\framework\src\android\widget\CheckedTextView.java') `
    (Join-Path $widget 'AbsListView.java') (Join-Path $root 'core\framework\src\android\widget\ListView.java') `
    (Join-Path $root 'core\framework\src\android\widget\Spinner.java') `
    (Join-Path $PSScriptRoot 'SwitchPlatformStyleTest.java') `
    (Join-Path $PSScriptRoot 'AppCompatVisualOverrideTest.java') `
    (Join-Path $PSScriptRoot 'ControlGeometryMeasureTest.java') `
    (Join-Path $PSScriptRoot 'PlatformDefaultStyleTest.java') `
    (Join-Path $PSScriptRoot 'ResourceMergeHostTest.java') `
    (Join-Path $PSScriptRoot 'AuroraThemeIconsTest.java') `
    (Join-Path $PSScriptRoot 'AlertDialogSurfaceTest.java') `
    (Join-Path $PSScriptRoot 'AlertDialogIconTest.java') `
    (Join-Path $PSScriptRoot 'MeglerNativeAlertTest.java') `
    (Join-Path $PSScriptRoot 'MeglerComposeAlertTest.java') `
    (Join-Path $root 'core\framework-overlay\megler\Hooks.java') `
    (Join-Path $root 'core\framework-overlay\megler\ComposeNativeControlStyle.java') `
    (Join-Path $root 'core\framework-overlay\megler\ComposeSemanticControls.java') `
    (Join-Path $PSScriptRoot 'ComposeSemanticControlsTest.java') `
    (Join-Path $root 'core\framework-overlay\megler\SwitchCompatStyle.java') `
    (Join-Path $PSScriptRoot 'SwitchCompatStyleTest.java') `
    (Join-Path $PSScriptRoot 'ComposeNativeControlStyleTest.java') `
    (Join-Path $root 'core\framework-overlay\megler\ProgressIndicatorStyle.java') `
    (Join-Path $PSScriptRoot 'ProgressIndicatorStyleTest.java') `
    (Join-Path $root 'core\framework\src\android\graphics\Region.java') `
    (Join-Path $root 'core\framework-overlay\android\graphics\RegionIterator.java') `
    (Join-Path $PSScriptRoot 'RegionTest.java')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
$iconStubs = Join-Path $Output 'icon-stubs'
New-Item -ItemType Directory -Force $iconStubs | Out-Null
& (Join-Path $Jdk 'bin\javac.exe') -source 8 -target 8 -d $iconStubs (Join-Path $PSScriptRoot 'stubs\megler\Native.java')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
$geometryStubs = Join-Path $Output 'geometry-stubs'
New-Item -ItemType Directory -Force $geometryStubs | Out-Null
& (Join-Path $Jdk 'bin\javac.exe') -source 8 -target 8 -d $geometryStubs (Join-Path $PSScriptRoot 'stubs\megler\Gfx.java')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$iconStubs;$FrameworkClasses" megler.AppUiProfileTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$iconStubs;$FrameworkClasses" megler.NativeTextSessionTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$Output;$FrameworkClasses" android.view.textclassifier.TextClassifierFallbackTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$Output;$FrameworkClasses" android.graphics.RegionTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$iconStubs;$FrameworkClasses" android.app.AlertDialogSurfaceTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$iconStubs;$FrameworkClasses" android.app.AlertDialogIconTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$iconStubs;$FrameworkClasses" android.app.MeglerNativeAlertTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$iconStubs;$FrameworkClasses" android.app.MeglerComposeAlertTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$iconStubs;$FrameworkClasses" megler.ComposeMenuTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$FrameworkClasses" android.widget.AuroraControlStyleTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$iconStubs;$FrameworkClasses" android.widget.AuroraSurfaceStyleTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$iconStubs;$FrameworkClasses" ActionBarHostTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$iconStubs;$FrameworkClasses" android.widget.ContextMenuTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$Output;$FrameworkClasses" android.content.res.PlatformDefaultStyleTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$Output;$FrameworkClasses" android.content.res.ResourceMergeHostTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$iconStubs;$FrameworkClasses" android.content.res.SwitchPlatformStyleTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$iconStubs;$FrameworkClasses" android.content.res.AppCompatVisualOverrideTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$iconStubs;$FrameworkClasses" megler.SwitchCompatStyleTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$iconStubs;$FrameworkClasses" megler.ProgressIndicatorStyleTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$iconStubs;$FrameworkClasses" megler.ComposeNativeControlStyleTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$iconStubs;$FrameworkClasses" megler.ComposeSemanticControlsTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$iconStubs;$FrameworkClasses" android.content.res.ControlGeometryMeasureTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $Jdk 'bin\java.exe') -cp "$geometryStubs;$Output;$iconStubs;$FrameworkClasses" android.content.res.AuroraThemeIconsTest
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
exit $LASTEXITCODE

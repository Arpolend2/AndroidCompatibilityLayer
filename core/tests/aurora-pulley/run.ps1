param(
    [Parameter(Mandatory = $true)][string]$Jdk,
    [Parameter(Mandatory = $true)][string]$FrameworkClasses,
    [Parameter(Mandatory = $true)][string]$FrameworkStubs,
    [Parameter(Mandatory = $true)][string]$Output
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
$javac = Join-Path $Jdk 'bin\javac.exe'
$java = Join-Path $Jdk 'bin\java.exe'
$hostStubs = Join-Path $Output 'host-stubs'
New-Item -ItemType Directory -Force $Output, $hostStubs | Out-Null
$classpath = "$Output;$FrameworkClasses;$FrameworkStubs"
& $javac -d $hostStubs (Join-Path $PSScriptRoot 'stubs\megler\Native.java') (Join-Path $PSScriptRoot 'stubs\megler\Gfx.java')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $javac -source 8 -target 8 -encoding UTF-8 -cp "$classpath;$hostStubs" -d $Output `
    (Join-Path $root 'core\framework\src\android\widget\AuroraSurfaceStyle.java') `
    (Join-Path $root 'core\framework-overlay\android\widget\AuroraControlStyle.java')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
$sources = @(
    'core\framework-overlay\megler\UiActions.java',
    'core\framework-overlay\megler\HeldTouch.java',
    'core\framework-overlay\megler\SystemThemeIcons.java',
    'core\framework-overlay\megler\NativeUiIcon.java',
    'core\framework\src\android\graphics\drawable\VectorDrawable.java',
    'core\framework-overlay\android\content\res\AuroraThemeIcons.java',
    'core\framework-overlay\megler\NativeCompatAppBar.java',
    'core\framework-overlay\megler\NativeComposeAppBar.java',
    'core\framework\src\megler\MenuImpl.java',
    'core\framework\src\megler\SimpleActionBar.java',
    'core\framework\src\megler\PulleyController.java',
    'core\framework\src\megler\AppBarGesture.java',
    'core\framework\src\android\widget\Toolbar.java',
    'core\framework\src\android\widget\AuroraPulleyMenu.java',
    'core\framework\src\android\widget\PopupMenu.java',
    'core\framework\src\android\widget\PopupWindow.java',
    'core\framework-overlay\android\widget\ListPopupWindow.java',
    'core\framework-overlay\megler\DecorView.java',
    'core\framework-overlay\megler\ViewRoot.java',
    'core\framework\src\android\view\WindowManagerImpl.java',
    'core\framework-overlay\android\app\Activity.java',
    'core\tests\aurora-pulley\stubs\androidx\appcompat\widget\Toolbar.java',
    'core\tests\aurora-pulley\stubs\android\support\v7\widget\Toolbar.java',
    'core\tests\aurora-pulley\stubs\androidx\appcompat\widget\ActionMenuView.java',
    'core\tests\aurora-pulley\stubs\androidx\appcompat\view\menu\ActionMenuItemView.java',
    'core\tests\aurora-pulley\stubs\android\support\v7\widget\ActionMenuView.java',
    'core\tests\aurora-pulley\stubs\android\support\v7\view\menu\ActionMenuItemView.java',
    'core\tests\aurora-pulley\stubs\androidx\compose\ui\platform\AndroidComposeView.java',
    'core\tests\aurora-pulley\MappedIconFixture.java',
    'core\tests\aurora-pulley\AuroraPulleyTest.java',
    'core\tests\aurora-pulley\AuroraPulleyUiTest.java',
    'core\tests\aurora-pulley\ViewRootNativeSuppressionTest.java',
    'core\tests\aurora-pulley\ViewRootTraceViewsTest.java',
    'core\tests\aurora-pulley\ViewRootRemovalTest.java'
) | ForEach-Object { Join-Path $root $_ }
& $javac -source 8 -target 8 -encoding UTF-8 -cp $classpath -d $Output $sources
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $javac -source 8 -target 8 -encoding UTF-8 -cp "$hostStubs;$classpath" -d $Output `
    (Join-Path $PSScriptRoot 'UiActionsAppBarTest.java') `
    (Join-Path $PSScriptRoot 'NativeCompatAppBarTest.java') `
    (Join-Path $PSScriptRoot 'NativeComposeAppBarTest.java')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
foreach ($test in @('android.widget.AuroraPulleyTest', 'android.widget.AuroraPulleyUiTest', 'megler.UiActionsAppBarTest', 'megler.NativeCompatAppBarTest', 'megler.NativeComposeAppBarTest', 'megler.ViewRootNativeSuppressionTest', 'megler.ViewRootTraceViewsTest', 'megler.ViewRootRemovalTest')) {
    & $java -cp "$hostStubs;$classpath" $test
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

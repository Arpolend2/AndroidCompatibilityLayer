@echo off
rem Copies Megler's source code, as it is now (uncommitted changes included), into release\megler-w10m-src to hand to
rem someone else; or into another folder:
rem   tools\copy-source.cmd [destination] [/git]
rem Left out, as .gitignore leaves them out: build\, release\, app\Megler\AppPackages\, .claude\, __pycache__\, *.user,
rem *.pdb, and the signing certificates (*.pfx, *.cer: a private key is not to be handed on; the other person signs with a
rem certificate of their own). /git takes .git (the history) too.
setlocal
set "SRC=%~dp0.."
for %%I in ("%SRC%") do set "SRC=%%~fI"
set "DEST=%~1"
if "%DEST%"=="" set "DEST=%SRC%\release\megler-w10m-src"
set "GITDIR=.git"
if /i "%~2"=="/git" set "GITDIR="

if exist "%DEST%\" echo %DEST% already exists: its files are replaced by the source's, others left as they are.
echo Copying %SRC%
echo      to %DEST%
robocopy "%SRC%" "%DEST%" /E /NFL /NDL /NJH /NP /R:1 /W:1 ^
  /XD "%SRC%\build" "%SRC%\release" "%SRC%\app\Megler\AppPackages" "%SRC%\.claude" __pycache__ .vs %GITDIR% ^
  /XF *.pfx *.cer *.user *.pdb
rem (robocopy: 0-7 mean done, 8 and over that something could not be copied.)
if errorlevel 8 (
    echo Some files could not be copied: see above.
    exit /b 1
)
echo Done: %DEST%
endlocal

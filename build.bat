@echo off
setlocal EnableExtensions DisableDelayedExpansion

rem Usage: build.bat [Release ^| Debug ^| clean]
set "PROJECT_DIR=%~dp0"
set "CONFIG=%~1"
if not defined CONFIG set "CONFIG=Release"
if /i "%CONFIG%"=="clean" goto :clean
if /i "%CONFIG%"=="Release" goto :build
if /i "%CONFIG%"=="Debug" goto :build
echo [AutoReflex] Unknown configuration "%CONFIG%". Use Release or Debug.
exit /b 1

:build
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo [AutoReflex] Install Visual Studio 2022 or Build Tools with the C++ workload.
    exit /b 1
)

set "MSBUILD="
for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe`) do if not defined MSBUILD set "MSBUILD=%%I"
if not exist "%MSBUILD%" (
    echo [AutoReflex] MSBuild not found.
    exit /b 1
)

echo [AutoReflex] Building %CONFIG% x64
"%MSBUILD%" "%PROJECT_DIR%AutoReflex.vcxproj" /p:Configuration=%CONFIG% /p:Platform=x64 /m /nologo /v:minimal || exit /b 1

if not defined AUTOREFLEX_DEPLOY_DIR set "AUTOREFLEX_DEPLOY_DIR=C:\auto_help\POE_FIXER\Plugins\AutoReflex"
set "OUT_DIR=%PROJECT_DIR%x64\%CONFIG%\Plugins\AutoReflex"
if not exist "%OUT_DIR%\AutoReflex.dll" (
    echo [AutoReflex] Build succeeded but AutoReflex.dll was not found.
    exit /b 1
)
if not exist "%AUTOREFLEX_DEPLOY_DIR%\" mkdir "%AUTOREFLEX_DEPLOY_DIR%" || exit /b 1
copy /y "%OUT_DIR%\AutoReflex.dll" "%AUTOREFLEX_DEPLOY_DIR%\" >nul || (
    echo [AutoReflex] Could not deploy AutoReflex.dll. Check whether POEFixer has it loaded.
    exit /b 1
)
if exist "%OUT_DIR%\AutoReflex.pdb" copy /y "%OUT_DIR%\AutoReflex.pdb" "%AUTOREFLEX_DEPLOY_DIR%\" >nul

if exist "%PROJECT_DIR%rules\*.json" (
    if not exist "%AUTOREFLEX_DEPLOY_DIR%\rules\" mkdir "%AUTOREFLEX_DEPLOY_DIR%\rules"
    copy /y "%PROJECT_DIR%rules\*.json" "%AUTOREFLEX_DEPLOY_DIR%\rules\" >nul 2>&1
)
echo [AutoReflex] Deployed AutoReflex.dll to "%AUTOREFLEX_DEPLOY_DIR%"
exit /b 0

:clean
for %%D in ("%PROJECT_DIR%obj" "%PROJECT_DIR%x64") do (
    if exist "%%~fD\" (
        rmdir /s /q "%%~fD" || exit /b 1
    )
)
echo [AutoReflex] Clean done.
exit /b 0

@echo off

setlocal

REM The copying of DLLs was formerly the primary function of the Post-Build Event
REM but localization, generating, and copying things around from different places is necessary to avoid duplication

REM NOTE: this batch file does not fail on error, it will continue processing (just like the way the built-in post-build event works)


IF /I "%~4" EQU "" (
	echo ERROR: This batch file is meant to be run from src\LucidViewer vcxproj's Post-Build Event
	echo;
	echo    It requires VS Macro parameters to function properly.
	exit /b 1
)

REM ----------- VARIABLES FROM Visual Studio -----------
REM these match the order in the call from post-build event

REM 32, 64 or ARM64
SET PLATFORM_ARCHITECTURE=%~1

REM base name of the project, to detect if we're building the VS2017 version
SET PROJECT_NAME=%~2

REM absolute path to src\LucidViewer, with trailing "\"
SET PROJECT_DIR=%~3

REM absolute path to the output dir (target to copy to) with trailing backslash
SET OUT_DIR_FULL_PATH=%~4


REM print the output
echo ----- Post-Build batch file: %0 -----
echo %% PLATFORM_ARCHITECTURE=%PLATFORM_ARCHITECTURE%
echo %% PROJECT_NAME=%PROJECT_NAME%
echo %% PROJECT_DIR=%PROJECT_DIR%
echo %% OUT_DIR_FULL_PATH=%OUT_DIR_FULL_PATH%



REM ----------- COPY COMMON CONFIG FILES -----------
REM these are common across all builds, regardless of architecture or version
echo + XCopy Config\* ...
xcopy "%PROJECT_DIR%Config\*" "%OUT_DIR_FULL_PATH%" /Y /C /D
echo ~ ErrorLevel: %ErrorLevel%

echo + XCopy LICENSE.txt ...
xcopy "%PROJECT_DIR%..\..\LICENSE.txt" "%OUT_DIR_FULL_PATH%" /Y /D
echo ~ ErrorLevel: %ErrorLevel%


REM ----------- COPY DLL FILES -----------
REM x64 (Lucid Viewer): all libraries are built from source by vcpkg (tools\offline\prepare.ps1), their
REM DLLs and the Visual C++ runtime are in deps\x64\bin. No prebuilt library of the repository is used.
IF /I "%PLATFORM_ARCHITECTURE%" EQU "X64VCPKG" (
	echo + XCopy x64 DLLs of vcpkg ...
	xcopy "%PROJECT_DIR%..\..\deps\x64\bin\*.dll" "%OUT_DIR_FULL_PATH%" /Y /D
	exit /b 0
)

REM ARM64: the libraries are built by vcpkg (CI), their DLLs are in deps\arm64\bin
IF /I "%PLATFORM_ARCHITECTURE%" EQU "ARM64" (
	echo + XCopy ARM64 DLLs of vcpkg ...
	xcopy "%PROJECT_DIR%..\..\deps\arm64\bin\*.dll" "%OUT_DIR_FULL_PATH%" /Y /D
	exit /b 0
)

REM the DLLs are in either the bin (32-bit) or bin64 (64-bit) folder of each library (structure by qbnu)
call :COPY_DLLS libjxl
call :COPY_DLLS libheif
call :COPY_DLLS libavif
call :COPY_DLLS lcms2
call :COPY_DLLS libraw


exit /b 0




REM ================================================================================

:COPY_DLLS

setlocal

SET DEP_NAME=%~1

REM set default as 32-bit version
SET SRC_DIR=%PROJECT_DIR%%DEP_NAME%\bin
IF /I "%PLATFORM_ARCHITECTURE%" EQU "64" (
	REM append "64" to the 32-bit version path
	SET SRC_DIR=%SRC_DIR%%PLATFORM_ARCHITECTURE%
)

echo + XCopy %PLATFORM_ARCHITECTURE%-bit DLLs for "%DEP_NAME%" if needed ...
xcopy "%SRC_DIR%\*.dll" "%OUT_DIR_FULL_PATH%" /Y /D
echo ~ ErrorLevel: %ErrorLevel%

exit /b %ErrorLevel%

REM ================================================================================

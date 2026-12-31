@echo off
setlocal
cd /d "%~dp0"
if exist "BuzzOnline.exe" goto packaged
python tools\rpcn.py --launcher "%~dp0dist\BuzzQuizWorldRecomp.exe"
goto done

:packaged
"BuzzOnline.exe" --launcher "%~dp0BuzzRPCN.exe"
goto done

:done
if errorlevel 1 (
    pause
    exit /b 1
)

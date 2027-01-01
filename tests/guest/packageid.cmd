@echo off
setlocal
set "dir=C:\t\WindowsApps\PocketNT.Sample_1.0.0.0_neutral__abcdefghijklm"
if not exist "%dir%" mkdir "%dir%"
copy /b /y C:\t\packageid.exe "%dir%\packageid.exe" >nul
C:\t\packageid.exe
"%dir%\packageid.exe" packaged
del "%dir%\packageid.exe"
rmdir "%dir%"

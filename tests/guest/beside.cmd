@echo off
rem A manifest in a file next to its program (src\beside.cpp).
cd /d C:\t
echo ^<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0"^>^<compatibility xmlns="urn:schemas-microsoft-com:compatibility.v1"^>^<application^>^<supportedOS Id="{8e0f7a12-bfb3-4fe8-b9a5-48fd50a15a9a}"/^>^</application^>^</compatibility^>^<dependency^>^<dependentAssembly^>^<assemblyIdentity type="win32" name="pnt.own" version="1.0.0.0"/^>^</dependentAssembly^>^</dependency^>^</assembly^>>beside.exe.manifest
mkdir pnt.own
echo ^<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0"^>^<assemblyIdentity type="win32" name="pnt.own" version="1.0.0.0"/^>^<file name="pntown.dll"/^>^</assembly^>>pnt.own\pnt.own.manifest
copy beside.exe pnt.own\pntown.dll >nul
beside.exe
del beside.exe.manifest
beside.exe
rd /s /q pnt.own

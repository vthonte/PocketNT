@echo off
cd /d c:\t
c:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe /nologo /target:library /out:pntmanaged.dll regfree.cs
c:\t\regfree.exe
del pntmanaged.dll

@echo off
"C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" "%~dp0hp'sInternal.vcxproj" /t:Rebuild /p:Configuration=Release /p:Platform=x64 /m /nologo > "%~dp0build_safe.log" 2>&1

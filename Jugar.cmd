@echo off
rem Abre el juego. La partida y los ajustes se guardan en la carpeta game.
rem Lo que llega del mando queda apuntado en tmp\jugar.txt, para arreglarlo si algo no responde.
set PS2X_PAD_LOG=1
if not exist "%~dp0tmp" mkdir "%~dp0tmp"
start "Shrek 2" /min /D "%~dp0game" cmd /c ""%~dp0build\game\ps2xRuntime\ps2EntryRunner.exe" "%~dp0game\SHREK2.ELF" 2> "%~dp0tmp\jugar.txt""

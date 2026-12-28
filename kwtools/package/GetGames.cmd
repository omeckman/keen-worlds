@echo off
rem Download the free games and put them into this folder. Nothing that is
rem already here is overwritten, so this can be started again at any time.
cd /d "%~dp0"
get-games\python\python.exe get-games\kwtools\kw_fetch_games.py . --cache get-games\downloads %*
set result=%errorlevel%
echo.
pause
exit /b %result%

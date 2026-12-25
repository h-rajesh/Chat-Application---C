@echo off
setlocal
cd /d "%~dp0"
echo Building C chat server...
gcc -std=c11 -Wall -Wextra -O2 src\server.c -o chat_server.exe -lws2_32
if errorlevel 1 (
  echo.
  echo Build failed. Check GCC and MinGW-w64 installation.
  pause
  exit /b 1
)
echo.
echo Starting chat server...
echo Open http://localhost:8080 in your browser.
echo Keep this window open. Press Ctrl+C to stop.
echo.
chat_server.exe

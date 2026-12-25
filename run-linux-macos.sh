#!/usr/bin/env bash
set -e
cd "$(dirname "$0")"
gcc -std=c11 -Wall -Wextra -O2 -pthread src/server.c -o chat_server
echo "Open http://localhost:8080 in your browser. Press Ctrl+C to stop."
./chat_server

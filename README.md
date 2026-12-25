# Relay — C Real-Time Multi-Client Chat

An intermediate C networking project with a browser-based interface. The C program is the actual server: it accepts browser connections, performs the WebSocket handshake, handles WebSocket frames, manages multiple clients on separate threads, broadcasts messages, tracks online users, and serves the frontend files.

## Features

- Real-time messaging over WebSockets (not timed HTTP polling)
- Multiple simultaneous browser clients (up to 100 configured slots)
- One shared `#general` room
- Display-name join flow
- Live online-user count
- Join/leave system notifications
- Recent in-memory message history (last 80 messages)
- Message length limits and basic input sanitization
- Responsive HTML/CSS/JavaScript interface
- C backend serves the web UI on the same port

## Requirements

### Windows
- MinGW-w64 GCC in PATH (GCC 8.1.0 is sufficient)
- Windows 10/11
- Modern browser

### Linux/macOS
- GCC or Clang
- pthreads
- Modern browser

No Node.js, npm, database, or third-party C library is required.

## Run on Windows (VS Code / PowerShell)

1. Extract the ZIP.
2. Open the `C_RealTime_Chat_System` folder in VS Code.
3. Open Terminal → New Terminal.
4. Verify GCC:
   ```powershell
   gcc --version
   ```
5. Start the server:
   ```powershell
   .\run.bat
   ```
6. Open **http://localhost:8080** in your browser.
7. Open the same URL in another browser tab or another browser and join with a different name. Send messages to verify multi-client broadcast.

Keep the terminal window open while chatting. Press `Ctrl+C` to stop the server.

## Run manually on Windows

```powershell
gcc -std=c11 -Wall -Wextra -O2 src\server.c -o chat_server.exe -lws2_32
.\chat_server.exe
```

## Run on Linux/macOS

```bash
chmod +x run-linux-macos.sh
./run-linux-macos.sh
```

Or manually:

```bash
gcc -std=c11 -Wall -Wextra -O2 -pthread src/server.c -o chat_server
./chat_server
```

Then visit http://localhost:8080.

## Project structure

```text
C_RealTime_Chat_System/
├── src/
│   └── server.c              # C TCP server, WebSocket protocol, threads
├── public/
│   ├── index.html            # Chat UI
│   ├── styles.css            # Responsive styling
│   └── app.js                # Browser WebSocket client
├── data/
│   └── .gitkeep
├── run.bat                   # Windows build + run
├── run-linux-macos.sh        # Linux/macOS build + run
├── README.md
└── .gitignore
```

## Architecture

```text
Browser A ── WebSocket ──┐
                         │
Browser B ── WebSocket ──┼── C server (TCP listener :8080)
                         │      ├── HTTP: serves public/ files
Browser C ── WebSocket ──┘      ├── WebSocket handshake (SHA-1 + Base64)
                                ├── One thread per connected client
                                ├── Shared client registry + mutex
                                ├── Broadcast to connected clients
                                └── Recent in-memory message history
```

## Protocol and implementation notes

- Browser clients connect to `/chat?name=DISPLAY_NAME`.
- The server validates the WebSocket upgrade and computes `Sec-WebSocket-Accept` using an included SHA-1/Base64 implementation.
- Client text frames are unmasked by the server according to the WebSocket framing rules.
- The browser sends plain text messages. The server uses the connected socket's registered display name rather than trusting a name sent with each message.
- Server-to-browser messages are JSON text frames.
- Client slots and history are protected by mutexes.
- Messages/history are held in memory and disappear when the server stops. Persistence and private conversations are good extension tasks.

## Test checklist

1. Start the server and open the site.
2. Join as `Asha`.
3. Open a second tab and join as `Ravi`.
4. Send a message from Asha; it should appear in both tabs.
5. Confirm the online count changes.
6. Close Ravi's tab; confirm a leave notification and online count update.
7. Refresh the page; confirm recent in-memory history is sent to the new connection while the server remains running.

## Troubleshooting

### `gcc is not recognized`
Install MinGW-w64 or add its `bin` directory to Windows PATH. Reopen VS Code after changing PATH.

### `Port 8080 is busy`
Another process is listening on port 8080. Close that process or change `#define PORT 8080` in `src/server.c`, rebuild, and open the new port.

### Page does not load
Make sure the server is running and start it from the project root. The server looks for the `public` directory relative to its current working directory.

### Page loads but chat says server unavailable
Check that the browser is using `http://localhost:8080` (not opening `index.html` directly) and that the server terminal is still running.

### Windows firewall prompt
For local testing, use the loopback address `localhost`. Do not allow public network access unless you understand and intend to expose the server.

## Resume description (edit to reflect what you personally understand)

**Relay — Real-Time Multi-Client Chat Application | C, TCP Sockets, WebSockets, HTML, CSS, JavaScript**
- Built a threaded C server that supports simultaneous browser clients using TCP sockets and the WebSocket protocol.
- Implemented WebSocket upgrade handshake, frame decoding, synchronized client management, and server-side message broadcasting.
- Developed a responsive browser chat interface with live presence updates, join/leave notifications, and recent message history.

## Scope and honest limitations

This is an educational intermediate project, not a production-ready messaging service. It has one public room, no user accounts/passwords, no TLS/WSS, no database persistence, no rate limiting, no moderation, and no robust long-term connection cleanup strategy. It is intended for local development. Do not expose it directly to the public internet or use it for sensitive conversations.

For a stronger next version, implement private rooms, persistent message storage (SQLite), rate limiting, TLS via a trusted library, and a test suite.

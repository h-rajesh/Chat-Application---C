const $ = id => document.getElementById(id);
let socket = null;
let displayName = "";
let reconnectTimer = null;
let manuallyClosed = false;

function initials(name) {
  return name.trim().split(/\s+/).slice(0,2).map(x => x[0] || "").join("").toUpperCase() || "G";
}
function toast(message) {
  const el = $("toast"); el.textContent = message; el.classList.add("show");
  setTimeout(() => el.classList.remove("show"), 2300);
}
function setConnection(online, text) {
  $("connectionDot").classList.toggle("live", online);
  $("connectionText").textContent = text;
  $("sideStatus").textContent = online ? "Connected to chat server" : text;
}
function addSystem(text) {
  const row = document.createElement("div"); row.className = "system-message";
  row.textContent = text; $("messages").appendChild(row); scrollBottom();
}
function addMessage(msg) {
  const row = document.createElement("article"); row.className = "message";
  const avatar = document.createElement("div"); avatar.className = "message-avatar"; avatar.textContent = initials(msg.name);
  const body = document.createElement("div"); body.className = "message-body";
  const meta = document.createElement("div"); meta.className = "message-meta";
  const name = document.createElement("b"); name.textContent = msg.name;
  const time = document.createElement("time"); time.textContent = msg.time || "";
  const text = document.createElement("div"); text.className = "message-text"; text.textContent = msg.text;
  meta.append(name,time); body.append(meta,text); row.append(avatar,body);
  $("messages").appendChild(row); scrollBottom();
}
function scrollBottom() {
  const area = document.querySelector(".chat-area"); area.scrollTop = area.scrollHeight;
}
function handleEvent(event) {
  if (event.type === "message") addMessage(event);
  else if (event.type === "system") addSystem(event.text);
  else if (event.type === "presence") {
    $("onlineCount").textContent = event.online;
    $("memberCount").textContent = event.online;
  }
}
function connect() {
  if (!displayName) return;
  manuallyClosed = false;
  const protocol = location.protocol === "https:" ? "wss:" : "ws:";
  socket = new WebSocket(`${protocol}//${location.host}/chat?name=${encodeURIComponent(displayName)}`);
  setConnection(false, "Connecting...");
  socket.addEventListener("open", () => {
    setConnection(true, "Connected");
    $("nameGate").classList.add("hidden");
    toast("You're connected. Say hello!");
  });
  socket.addEventListener("message", e => {
    try { handleEvent(JSON.parse(e.data)); } catch (_) { console.warn("Ignored malformed server event"); }
  });
  socket.addEventListener("close", () => {
    setConnection(false, "Connection lost");
    if (!manuallyClosed) {
      toast("Connection lost. Reconnecting...");
      clearTimeout(reconnectTimer);
      reconnectTimer = setTimeout(connect, 1800);
    }
  });
  socket.addEventListener("error", () => setConnection(false, "Server unavailable"));
}
$("nameForm").addEventListener("submit", e => {
  e.preventDefault();
  const value = $("nameInput").value.trim().replace(/\s+/g," ");
  if (!value) return;
  displayName = value.slice(0,25);
  $("currentUser").textContent = displayName;
  $("avatar").textContent = initials(displayName);
  $("memberName").textContent = displayName;
  $("memberAvatar").textContent = initials(displayName);
  $("nameGate").classList.add("hidden");
  connect();
});
$("composer").addEventListener("submit", e => {
  e.preventDefault();
  const input = $("messageInput"), value = input.value.trim();
  if (!value) return;
  if (!socket || socket.readyState !== WebSocket.OPEN) { toast("Not connected to the server yet."); return; }
  socket.send(value);
  input.value = ""; input.style.height = "auto"; input.focus();
});
$("messageInput").addEventListener("keydown", e => {
  if (e.key === "Enter" && !e.shiftKey) { e.preventDefault(); $("composer").requestSubmit(); }
});
$("messageInput").addEventListener("input", e => {
  e.target.style.height = "auto"; e.target.style.height = Math.min(e.target.scrollHeight,110) + "px";
});
window.addEventListener("beforeunload", () => { manuallyClosed = true; if (socket) socket.close(); });

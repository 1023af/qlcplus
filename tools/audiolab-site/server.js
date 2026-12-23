// Audio Lab (site sozinho, sem QLC+): RTA + detetor de feedback no telemóvel,
// o mesmo ecrã em todos os aparelhos, perfis e histórico guardados aqui.
// Fala o mesmo protocolo que o /audiolab do QLC+ Ultimate ("QLC+LIVE|audio|…"),
// por isso a página é a mesma.
"use strict";

const http = require("http");
const fs = require("fs");
const path = require("path");
const crypto = require("crypto");
const { WebSocketServer } = require("ws");

const PORT = +(process.env.PORT || 8080);
const KEY = (process.env.AUDIOLAB_KEY || "").trim();
const DATA = process.env.DATA_DIR || path.join(__dirname, "data");
const DB = path.join(DATA, "profiles.json");
const PAGE = fs.readFileSync(path.join(__dirname, "public", "audiolab.html"), "utf8")
  .replace("<script>\n(() => {", "<script>window.AUDIOLAB_SITE = true;</script>\n<script>\n(() => {")
  // app instalável (PWA): ecrã principal do iPhone, "Instalar" no Chrome/Edge do PC
  .replace("</head>", [
    '<link rel="manifest" href="/manifest.webmanifest?k=__AL_KEY__">',
    '<link rel="apple-touch-icon" href="/icons/apple-touch-icon.png">',
    '<link rel="icon" type="image/png" href="/icons/icon-192.png">',
    '<meta name="apple-mobile-web-app-capable" content="yes">',
    '<meta name="mobile-web-app-capable" content="yes">',
    '<meta name="apple-mobile-web-app-status-bar-style" content="black">',
    '<meta name="apple-mobile-web-app-title" content="Audio Lab">',
    '<script>if ("serviceWorker" in navigator) navigator.serviceWorker.register("/sw.js").catch(() => {});</script>',
    "</head>"].join("\n"));
const ICONS = {};
for (const f of ["icon-192.png", "icon-512.png", "maskable-512.png", "apple-touch-icon.png"])
  ICONS["/icons/" + f] = fs.readFileSync(path.join(__dirname, "public", "icons", f));
// sem cache: a app é sempre a versão do servidor (atualiza com o GitHub);
// só existe para o Chrome/Edge a poderem instalar
const SW = "self.addEventListener('install', () => self.skipWaiting());\n" +
  "self.addEventListener('activate', (e) => e.waitUntil(self.clients.claim()));\n" +
  "self.addEventListener('fetch', () => {});\n";
function manifest(k) {
  return JSON.stringify({
    name: "Audio Lab", short_name: "Audio Lab",
    description: "RTA e detetor de feedback",
    start_url: "/?k=" + encodeURIComponent(k), scope: "/", id: "/",
    display: "standalone", orientation: "any",
    background_color: "#000000", theme_color: "#000000", lang: "pt-PT",
    icons: [
      { src: "/icons/icon-192.png", sizes: "192x192", type: "image/png" },
      { src: "/icons/icon-512.png", sizes: "512x512", type: "image/png" },
      { src: "/icons/maskable-512.png", sizes: "512x512", type: "image/png", purpose: "maskable" }
    ]
  });
}

// ---------------------------------------------------------------- history
const MERGE = 0.03, MAX_ENTRIES = 100, MAX_PROFILES = 40, MAX_CURVES = 8, MAX_CURVE_POINTS = 512;
const THIRDS = [20, 25, 31.5, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600,
  2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500, 16000, 20000];
const r1 = (v) => Math.round(v * 10) / 10;
const nf = (v, d) => v.toLocaleString("pt-PT", { minimumFractionDigits: d, maximumFractionDigits: d });
function label(f) { return f >= 1000 ? nf(f / 1000, f >= 10000 ? 1 : 2) + " kHz" : Math.round(f) + " Hz"; }
function third(f) { return THIRDS.reduce((b, x) => Math.abs(Math.log(x / f)) < Math.abs(Math.log(b / f)) ? x : b, THIRDS[0]); }

function advice(f, mq, n) {
  const q = Math.round(Math.max(6, Math.min(20, mq > 0 ? mq : 10)));
  const cut = n <= 1 ? -3 : n <= 3 ? -6 : -9;
  const mag = Math.pow(10, Math.floor(Math.log10(f)) - 1), sweep = Math.round(f / mag) * mag;
  let note;
  if (f < 150) note = "Grave: liga o corte de graves (HPF / LOW CUT) do micro ou baixa o LOW.";
  else if (f > 8000) note = "Muito agudo, acima do MID da mesa: baixa um pouco o HI ou usa o EQ gráfico.";
  else note = "Mesa analógica: MID em " + label(sweep) + ", corta só o necessário (o Q do MID é largo). EQ gráfico: banda " + label(third(f)) + ".";
  if (n >= 4) note += " Repete-se muito: afasta o micro da coluna/monitor ou baixa o ganho.";
  return { f: r1(f), q, cutDb: cut, band31: third(f), sweep, label: label(f), note };
}
function findIdx(hist, f) {
  let best = -1, bd = MERGE;
  hist.forEach((e, i) => { const d = Math.abs(e.f - f) / f; if (d <= bd) { bd = d; best = i; } });
  return best;
}
// kind: "fb" (feedback, default), "maybe" (suspect) or "ring" (the room rings there)
const weight = (e) => (e.n || 0) * 100 + (e.r || 0) * 10 + (e.s || 0);
function histAdd(hist, f, db, q, now, kind) {
  if (!(f >= 20 && f <= 20000)) return false;
  if (!isFinite(db)) db = -120;
  if (!isFinite(q) || q < 0) q = 0;
  kind = kind === "maybe" || kind === "suspect" ? "s" : kind === "ring" ? "r" : "n";
  const i = findIdx(hist, f);
  if (i >= 0) {
    const e = hist[i], seen = (e.n || 0) + (e.s || 0) + (e.r || 0);
    e.f = (e.f * seen + f) / (seen + 1);
    e[kind] = (e[kind] || 0) + 1;
    if (kind === "n") e.cut = false;      // it came back: the correction was not enough
    e.max = Math.max(e.max, db);
    if (q > 0) e.q = e.q > 0 ? Math.max(e.q, q) : q;
    e.last = now;
    return true;
  }
  if (hist.length >= MAX_ENTRIES) {
    // suspects go first, then rings, then the feedbacks seen least; oldest on a tie
    let drop = 0;
    hist.forEach((e, k) => { const b = hist[drop]; if (weight(e) < weight(b) || (weight(e) === weight(b) && e.last < b.last)) drop = k; });
    hist.splice(drop, 1);
  }
  hist.push({ f, n: kind === "n" ? 1 : 0, s: kind === "s" ? 1 : 0, r: kind === "r" ? 1 : 0, max: db, q, first: now, last: now, cut: false });
  return true;
}
function histJson(hist) {
  return hist.slice().sort((a, b) => (b.n || 0) - (a.n || 0) || (b.r || 0) - (a.r || 0) || (b.s || 0) - (a.s || 0) || b.last - a.last).map((e) =>
    Object.assign(advice(e.f, e.q, Math.max(1, e.n || 0)), { n: e.n || 0, s: e.s || 0, r: e.r || 0,
      kind: e.n ? "fb" : e.r ? "ring" : "maybe", max: r1(e.max), first: e.first, last: e.last, cut: !!e.cut }));
}

// ---------------------------------------------------------------- profiles (file)
let db = { active: "geral", profiles: [] };
function load() {
  try { db = JSON.parse(fs.readFileSync(DB, "utf8")); } catch (e) { db = { active: "geral", profiles: [] }; }
  if (!Array.isArray(db.profiles)) db.profiles = [];
  db.profiles = db.profiles.filter((p) => p && p.id && p.name).slice(0, MAX_PROFILES);
  for (const p of db.profiles) {
    if (!Array.isArray(p.hist)) p.hist = [];
    if (!Array.isArray(p.curves)) p.curves = [];
    p.note = String(p.note || "").slice(0, 1000);
  }
  ensure();
}
function ensure() {
  if (!db.profiles.length) db.profiles.push({ id: "geral", name: "Geral", note: "", created: Date.now(), hist: [], curves: [] });
  if (!db.profiles.some((p) => p.id === db.active)) db.active = db.profiles[0].id;
}
let saveTimer = null;
function save() {
  clearTimeout(saveTimer);
  saveTimer = setTimeout(() => {
    try {
      fs.mkdirSync(DATA, { recursive: true });
      fs.writeFileSync(DB + ".tmp", JSON.stringify(db));
      fs.renameSync(DB + ".tmp", DB);
    } catch (e) { console.error("não consegui gravar", e.message); }
  }, 300);
}
const active = () => db.profiles.find((p) => p.id === db.active);
const clean = (t) => String(t || "").replace(/\s+/g, " ").trim().slice(0, 60);

function histMessage() {
  const profiles = db.profiles.map((p) => ({ id: p.id, name: p.name, note: p.note, n: p.hist.length,
    last: p.hist.reduce((m, e) => Math.max(m, e.last || 0), 0) }));
  return "LIVE|audio|hist|" + JSON.stringify({ active: db.active, profiles, hist: histJson(active().hist), curves: active().curves || [] });
}

// ---------------------------------------------------------------- commands
let lastFrame = "", lastFrameAt = 0, ring = "{}", gen = "{}";
function command(args) {
  // args = ["audio", sub, …]
  const a = (i) => (i < args.length ? args[i] : "");
  const sub = a(1), op = a(2), now = Date.now();
  if (sub === "frame") {
    const raw = args.slice(2).join("|");
    if (raw.length > 16384) return null;
    try { const o = JSON.parse(raw); if (!o || typeof o !== "object" || Array.isArray(o)) return null; lastFrame = JSON.stringify(o); }
    catch (e) { return null; }
    lastFrameAt = now;
    return "LIVE|audio|frame|" + lastFrame;
  }
  if (sub === "stop") { lastFrame = ""; lastFrameAt = 0; return "LIVE|audio|stop"; }
  if (sub === "get") return (!lastFrameAt || now - lastFrameAt > 3000) ? "LIVE|audio|stop" : "LIVE|audio|frame|" + lastFrame;
  if (sub === "hist") {
    const h = active().hist;
    let ch = false;
    if (op === "add") ch = histAdd(h, +a(3), +a(4), +a(5), now, a(6));
    else if (op === "cut") { const i = findIdx(h, +a(3)); if (i >= 0) { h[i].cut = a(4) !== "0"; ch = true; } }
    else if (op === "del") { const i = findIdx(h, +a(3)); if (i >= 0) { h.splice(i, 1); ch = true; } }
    else if (op === "clear") { h.length = 0; ch = true; }
    if (ch) save();
    return histMessage();
  }
  if (sub === "gen") {
    // estado do gerador (ruído rosa / tom): quem toca publica, qualquer um pode pedir para parar
    if (op === "set") {
      const raw = args.slice(3).join("|");
      if (raw.length > 2048) return null;
      try { const o = JSON.parse(raw); if (!o || typeof o !== "object" || Array.isArray(o)) return null; gen = JSON.stringify(o); }
      catch (e) { return null; }
    }
    return "LIVE|audio|gen|" + gen;
  }
  if (sub === "ring") {
    // estado do assistente de ring-out, igual em todos os aparelhos (só em memória)
    if (op === "set") {
      const raw = args.slice(3).join("|");
      if (raw.length > 8192) return null;
      try { const o = JSON.parse(raw); if (!o || typeof o !== "object" || Array.isArray(o)) return null; ring = JSON.stringify(o); }
      catch (e) { return null; }
    }
    return "LIVE|audio|ring|" + ring;
  }
  if (sub === "curve") {
    const p = active();
    let ch = false;
    if (op === "add") {
      let o = null;
      try { o = JSON.parse(args.slice(3).join("|")); } catch (e) {}
      if (o && Array.isArray(o.sp) && o.sp.length && o.sp.length <= MAX_CURVE_POINTS) {
        const sp = o.sp.map((v) => Math.round(Math.max(-200, Math.min(20, isFinite(+v) ? +v : -200))));
        const name = clean(o.name).slice(0, 40) || "Curva " + (p.curves.length + 1);
        while (p.curves.length >= MAX_CURVES) p.curves.shift();
        p.curves.push({ id: crypto.randomBytes(4).toString("hex"), name, t: now, sp });
        ch = true;
      }
    } else if (op === "del") {
      const i = p.curves.findIndex((c) => c.id === a(3));
      if (i >= 0) { p.curves.splice(i, 1); ch = true; }
    }
    if (ch) save();
    return histMessage();
  }
  if (sub === "prof") {
    let ch = false;
    const find = (id) => db.profiles.find((p) => p.id === id);
    if (op === "new") {
      const n = clean(a(3));
      if (n && db.profiles.length < MAX_PROFILES) {
        const src = active();
        const p = { id: crypto.randomBytes(5).toString("hex"), name: n, note: "", created: now, hist: [], curves: [] };
        if (a(4) === "copy") { p.hist = JSON.parse(JSON.stringify(src.hist)); p.curves = JSON.parse(JSON.stringify(src.curves || [])); p.note = src.note; }
        db.profiles.push(p); db.active = p.id; ch = true;
      }
    } else if (op === "use") { if (find(a(3))) { db.active = a(3); ch = true; } }
    else if (op === "ren") { const p = find(a(3)), n = clean(args.slice(4).join("|")); if (p && n) { p.name = n; ch = true; } }
    else if (op === "note") { const p = find(a(3)); if (p) { p.note = args.slice(4).join("|").slice(0, 1000); ch = true; } }
    else if (op === "del") { const i = db.profiles.findIndex((p) => p.id === a(3)); if (i >= 0) { db.profiles.splice(i, 1); ensure(); ch = true; } }
    if (ch) save();
    return histMessage();
  }
  if (sub === "advice") {
    const f = Math.max(20, Math.min(20000, +a(2) || 1000));
    return "LIVE|audio|advice|" + JSON.stringify(advice(f, +a(3), Math.max(1, parseInt(a(4)) || 1)));
  }
  return null;
}

// ---------------------------------------------------------------- http + websocket
function keyOk(k) {
  if (!KEY) return true;
  const x = Buffer.from(String(k || "")), y = Buffer.from(KEY);
  return x.length === y.length && crypto.timingSafeEqual(x, y);
}
const server = http.createServer((req, res) => {
  const u = new URL(req.url, "http://x");
  if (u.pathname === "/health") { res.writeHead(200, { "Content-Type": "text/plain" }); return res.end("ok"); }
  if (ICONS[u.pathname]) {
    res.writeHead(200, { "Content-Type": "image/png", "Cache-Control": "public, max-age=86400" });
    return res.end(ICONS[u.pathname]);
  }
  if (u.pathname === "/sw.js") {
    res.writeHead(200, { "Content-Type": "text/javascript", "Cache-Control": "no-cache" });
    return res.end(SW);
  }
  if (u.pathname === "/manifest.webmanifest") {
    if (!keyOk(u.searchParams.get("k"))) { res.writeHead(401); return res.end(); }
    res.writeHead(200, { "Content-Type": "application/manifest+json", "Cache-Control": "no-cache" });
    return res.end(manifest(u.searchParams.get("k") || ""));
  }
  if (u.pathname === "/" || u.pathname === "/audiolab") {
    if (!keyOk(u.searchParams.get("k"))) {
      res.writeHead(401, { "Content-Type": "text/html; charset=utf-8" });
      return res.end('<!DOCTYPE html><meta name="viewport" content="width=device-width"><body style="background:#000;color:#fff;font:18px system-ui;padding:24px">Falta a chave: abre o link completo (…/?k=CHAVE).</body>');
    }
    res.writeHead(200, { "Content-Type": "text/html; charset=utf-8", "Cache-Control": "no-store",
      "Permissions-Policy": "microphone=(self)", "X-Content-Type-Options": "nosniff", "Referrer-Policy": "no-referrer" });
    return res.end(PAGE.replace("__AL_KEY__", encodeURIComponent(u.searchParams.get("k") || "")));
  }
  res.writeHead(404, { "Content-Type": "text/plain" }); res.end("404");
});

const wss = new WebSocketServer({ noServer: true, maxPayload: 32 * 1024 });
server.on("upgrade", (req, sock, head) => {
  const u = new URL(req.url, "http://x");
  if (u.pathname !== "/ws" || !keyOk(u.searchParams.get("k")) || wss.clients.size >= 30) {
    sock.write("HTTP/1.1 401 Unauthorized\r\n\r\n"); return sock.destroy();
  }
  wss.handleUpgrade(req, sock, head, (ws) => wss.emit("connection", ws));
});
function broadcast(msg) { for (const c of wss.clients) if (c.readyState === 1) c.send(msg); }
wss.on("connection", (ws) => {
  ws.alive = true; ws.count = 0; ws.since = Date.now();
  ws.on("pong", () => { ws.alive = true; });
  ws.on("message", (data) => {
    const now = Date.now();
    if (now - ws.since > 1000) { ws.since = now; ws.count = 0; }
    if (++ws.count > 60) return;                     // max 60 mensagens/s por aparelho
    const s = String(data);
    if (!s.startsWith("QLC+LIVE|audio|")) return;
    const reply = command(s.split("|").slice(1));
    if (!reply) return;
    const sub = s.split("|")[2];
    if (sub === "get" || sub === "advice" || ((sub === "ring" || sub === "gen") && s.split("|")[3] !== "set")) ws.send(reply); else broadcast(reply);
  });
});
setInterval(() => { for (const c of wss.clients) { if (!c.alive) { c.terminate(); continue; } c.alive = false; c.ping(); } }, 20000);

load();
server.listen(PORT, () => console.log("Audio Lab na porta " + PORT + (KEY ? " (com chave)" : " (SEM chave)")));
module.exports = { command, histJson, advice, _db: () => db };

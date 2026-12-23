// Testes rápidos da lógica do servidor (sem rede): node test.js
process.env.DATA_DIR = require("fs").mkdtempSync(require("os").tmpdir() + "/al-");
process.env.PORT = "0";
const assert = require("assert");
const { command, _db } = require("./server.js");
const J = (m) => JSON.parse(m.slice(m.indexOf("|", 11) + 1));
assert.equal(command(["audio", "get"]), "LIVE|audio|stop");
assert.ok(command(["audio", "frame", '{"src":"iPhone","sp":[1,2]}']).startsWith("LIVE|audio|frame|{"));
assert.equal(command(["audio", "frame", "lixo"]), null);
assert.equal(command(["audio", "frame", "x".repeat(20000)]), null);
assert.ok(command(["audio", "get"]).includes("iPhone"));
assert.equal(command(["audio", "stop"]), "LIVE|audio|stop");
let h = J(command(["audio", "hist", "add", "2500", "-20", "12"]));
h = J(command(["audio", "hist", "add", "2540", "-14", "18"]));
assert.equal(h.hist.length, 1); assert.equal(h.hist[0].n, 2); assert.equal(h.hist[0].f, 2520); assert.equal(h.hist[0].cutDb, -6);
assert.equal(h.hist[0].label, "2,52 kHz"); assert.ok(h.hist[0].note.includes("MID em 2,50 kHz"));
assert.equal(J(command(["audio", "hist", "add", "5", "0", "0"])).hist.length, 1);
assert.ok(J(command(["audio", "hist", "cut", "2530", "1"])).hist[0].cut);
assert.ok(!J(command(["audio", "hist", "add", "2510", "-10", "0"])).hist[0].cut);  // voltou
let p = J(command(["audio", "prof", "new", "Mic roxo"]));
assert.equal(p.profiles.length, 2); assert.equal(p.hist.length, 0);
const roxo = p.active;
command(["audio", "hist", "add", "630", "-25", "11"]);
p = J(command(["audio", "prof", "note", roxo, "ganho 12h ", " HPF"]));
assert.equal(p.profiles[1].note, "ganho 12h | HPF");
p = J(command(["audio", "prof", "use", "geral"])); assert.equal(p.hist.length, 1); assert.equal(p.hist[0].f, 2516.7);
p = J(command(["audio", "prof", "new", "Roxo auditório", "copy"])); assert.equal(p.hist.length, 1);
p = J(command(["audio", "prof", "del", p.active])); assert.equal(p.profiles.length, 2);
p = J(command(["audio", "prof", "del", "geral"])); p = J(command(["audio", "prof", "del", roxo]));
assert.equal(p.profiles.length, 1); assert.equal(p.profiles[0].name, "Geral"); assert.equal(p.hist.length, 0);
const a = J(command(["audio", "advice", "90", "10", "1"])); assert.ok(a.note.includes("HPF"));
assert.equal(J(command(["audio", "advice", "347", "10", "5"])).sweep, 350);
// curvas e ring-out
let c = J(command(["audio", "curve", "add", '{"name":"Antes","sp":[-40.4,-500,90]}']));
assert.equal(c.curves.length, 1); assert.deepEqual(c.curves[0].sp, [-40, -200, 20]); assert.equal(c.curves[0].name, "Antes");
assert.equal(J(command(["audio", "curve", "add", '{"sp":[]}'])).curves.length, 1);
for (let i = 0; i < 10; i++) c = J(command(["audio", "curve", "add", '{"sp":[-50]}']));
assert.equal(c.curves.length, 8); assert.notEqual(c.curves[0].name, "Antes");
assert.equal(J(command(["audio", "curve", "del", c.curves[0].id])).curves.length, 7);
assert.equal(command(["audio", "ring"]), "LIVE|audio|ring|{}");
assert.equal(command(["audio", "ring", "set", '{"step":2}']), 'LIVE|audio|ring|{"step":2}');
assert.equal(command(["audio", "ring", "set", "x"]), null);
assert.equal(command(["audio", "ring"]), 'LIVE|audio|ring|{"step":2}');
assert.equal(command(["audio", "gen"]), "LIVE|audio|gen|{}");
assert.equal(command(["audio", "gen", "set", '{"on":true}']), 'LIVE|audio|gen|{"on":true}');
assert.equal(command(["audio", "gen", "set", "x".repeat(3000)]), null);
// suspects and ringing are kept too
command(["audio", "hist", "clear"]);
command(["audio", "hist", "add", "4000", "-30", "10", "maybe"]);
command(["audio", "hist", "add", "4040", "-28", "10", "ring"]);
let k = J(command(["audio", "hist", "add", "800", "-20", "12", "fb"])).hist;
assert.equal(k.length, 2); assert.equal(k[0].kind, "fb"); assert.equal(k[0].n, 1);
assert.equal(k[1].kind, "ring"); assert.equal(k[1].n, 0); assert.equal(k[1].s, 1); assert.equal(k[1].r, 1);
k = J(command(["audio", "hist", "add", "4000", "-10", "10"])).hist;      // no kind = feedback
assert.equal(k[0].f > 3900 && k[0].kind, "fb");
console.log("ok: todos os testes passaram");
process.exit(0);

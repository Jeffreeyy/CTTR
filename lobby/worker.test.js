import { test, after } from "node:test";
import assert from "node:assert/strict";
import { Miniflare, convertV4MiniflareOptions } from "miniflare";
import { once } from "node:events";
import WebSocket from "ws";
import { readFileSync } from "node:fs";
import { execFile } from "node:child_process";
import { promisify } from "node:util";
import { setTimeout as delay } from "node:timers/promises";

const config = JSON.parse(readFileSync(new URL("./wrangler.jsonc", import.meta.url)));
const runtime = new Miniflare(convertV4MiniflareOptions({
  host: "127.0.0.1",
  cf: { country: "NL" },
  // The whole suite shares one loopback address, including the native clients.
  ratelimits: { ATTEMPTS: { ...config.ratelimits[0], simple: { ...config.ratelimits[0].simple, limit: 90 } } },
  port: process.env.CTTR_LOBBY_TEST ? 8787 : 0,
  name: config.name,
  modules: true, scriptPath: config.main, compatibilityDate: config.compatibility_date,
  durableObjects: { ROOMS: { className: "Room", useSQLite: true } }
}));
after(() => runtime.dispose());

if (process.env.CTTR_LOBBY_TEST) {
  test("native Windows clients", { timeout: 60000 }, async () => {
    await runtime.ready;
    await promisify(execFile)(process.env.CTTR_LOBBY_TEST, ["ws://127.0.0.1:8787"],
      { timeout: 55000, windowsHide: true });
  });
}

async function connect(route, code, racing=true, name, flags=false, modes=false, continuity=false) {
  const url = new URL((modes ? "/v3/" : name === undefined ? "/v1/" : "/v2/") + route, await runtime.ready);
  url.protocol = "ws:";
  const headers = code === undefined ? {} : { "X-CTTR-Code": code };
  if (name !== undefined) headers["X-CTTR-Name"]=name;
  headers["X-CTTR-Country"]="DE"; // untrusted client input
  if (flags) headers["X-CTTR-Flags"]="1";
  if (racing) headers["X-CTTR-Netplay"]=continuity?"4":"1";
  const socket = new WebSocket(url, { headers });
  const queue = [];
  let receive;
  socket.addEventListener("message", ({ data }) => {
    if (receive) {
      receive(data);
      receive = undefined;
    } else queue.push(data);
  });
  const status = await new Promise((resolve, reject) => {
    socket.once("open", () => resolve(101));
    socket.once("error", reject);
    socket.once("unexpected-response", (request, response) => {
      request.destroy();
      resolve(response.statusCode);
    });
  });
  if (status !== 101) return status;
  return {
    socket,
    read: () => queue.length ? Promise.resolve(queue.shift()) : new Promise(resolve => { receive = resolve; })
  };
}

test("v3 modes are host-only, revision-bound, locked during play and retained after stop", {timeout:10000}, async () => {
  const open=(code,name)=>connect(code?"join":"host",code,true,name,true,true);
  const host=await open(undefined,"HOST");
  const initial=await host.read();
  const code=initial.split(" ")[1];
  assert.equal(initial,`GRID ${code} 0 0:0 000HOST:NL - - - - - - -`);
  assert.equal(await connect("join",code,true,"OLD"),404);
  host.socket.send("MODE 1");
  assert.equal(await host.read(),`GRID ${code} 0 1:1 000HOST:NL - - - - - - -`);
  const guest=await open(code,"SAM");
  const both=[host,guest];
  async function check(mode,rev,h=0,g=0) {
    for (const [i,p] of both.entries())
      assert.equal(await p.read(),`GRID ${code} ${i} ${mode}:${rev} ${h}00HOST:NL ${g}10SAM:NL - - - - - -`);
  }
  await check(1,1);
  guest.socket.send("MODE 3");
  guest.socket.send("READY 1 1");
  await check(1,1,0,1);
  host.socket.send("READY 1 1");
  await check(1,1,1,1);
  host.socket.send("MODE 2");
  await check(2,2);
  guest.socket.send("READY 1 1");
  await check(2,2);
  host.socket.send("MODE 3");
  await check(3,3);
  host.socket.send("READY 1 3");
  await check(3,3,1);
  guest.socket.send("READY 1 3");
  await check(3,3,1,1);
  host.socket.send("START");
  const play=await host.read();
  assert.match(play,/^PLAY [a-f0-9]{8}$/);
  assert.equal(await guest.read(),play);
  host.socket.send("MODE 0");
  host.socket.send("PING");
  await check(3,3,1,1);
  // Older v3 clients expect either participant to release the room.
  guest.socket.send("STOP "+play.slice(5));
  for (const p of both) assert.equal(await p.read(),"STOP "+play.slice(5));
  await check(3,3);
  host.socket.send("MODE 0");
  await check(0,4);
  const closed=once(guest.socket,"close");
  guest.socket.send("MODE 4");
  assert.equal((await closed)[0],1008);
  host.socket.close();
});

test("v3 continuity keeps original seats, only host can stop and last guest can leave", {timeout:10000}, async () => {
  const open=(code,name)=>connect(code?"join":"host",code,true,name,false,true,true);
  const host=await open(undefined,"HOST");
  const code=(await host.read()).split(" ")[1];
  assert.equal(await connect("join",code,true,"OLD",false,true),426);
  const middle=await open(code,"SAM");
  await Promise.all([host.read(),middle.read()]);
  const guest=await open(code,"LAST");
  const players=[host,middle,guest];
  const roster=()=>Promise.all(players.map(p=>p.read()));
  await roster();
  for (const p of players) {
    p.socket.send("READY 1 0");
    await roster();
  }
  host.socket.send("START");
  const [play,...other]=await roster();
  assert.match(play,/^PLAY [a-f0-9]{8}$/);
  assert.deepEqual(other,[play,play]);
  const id=play.slice(5);
  const input="I "+id+" 00000000 8080808000004000 00000000";
  middle.socket.send("STOP "+id);
  middle.socket.send(input);
  assert.equal(await host.read(),"1"+input);
  assert.equal(await guest.read(),"1"+input);
  middle.socket.close();
  for (const [i,p] of [[0,host],[2,guest]])
    assert.equal(await p.read(),`GRID ${code} ${i} 0:0 100HOST - 120LAST - - - - -`);
  assert.equal(await open(code,"LATE"),423);
  guest.socket.send(input);
  assert.equal(await host.read(),"2"+input);
  guest.socket.close();
  assert.equal(await host.read(),`GRID ${code} 0 0:0 100HOST - - - - - - -`);
  host.socket.send(input);
  host.socket.send("STOP "+id);
  assert.equal(await host.read(),"STOP "+id);
  assert.equal(await host.read(),`GRID ${code} 0 0:0 000HOST - - - - - - -`);
  host.socket.close();
});

test("v3 loading times out a silent guest and keeps the host playing", {timeout:20000}, async () => {
  const host=await connect("host",undefined,true,"HOST",false,true,true);
  const code=(await host.read()).split(" ")[1];
  const guest=await connect("join",code,true,"GUEST",false,true,true);
  const both=()=>Promise.all([host.read(),guest.read()]);
  await both();
  host.socket.send("READY 1 0");
  await both();
  guest.socket.send("READY 1 0");
  await both();
  host.socket.send("START");
  const [play]=await both();
  assert.match(play,/^PLAY [a-f0-9]{8}$/);
  const closed=once(guest.socket,"close");
  // No racing inputs during cold boot. Only the host sends heartbeats.
  for (let i=0;i<2;++i) {
    await delay(3500);
    host.socket.send("PING");
    assert.match(await host.read(),/100HOST 110GUEST/);
  }
  await delay(3500);
  host.socket.send("PING");
  assert.equal(await host.read(),`GRID ${code} 0 0:0 100HOST - - - - - - -`);
  assert.equal((await closed)[0],4001);
  assert.equal(await connect("join",code,true,"LATE",false,true,true),423);
  host.socket.close();
});

test("host sees its own country immediately and both players see both flags after joining", {timeout: 10000}, async () => {
  const host=await connect("host",undefined,true,"RACER",true);
  const initial=await host.read();
  const code=initial.split(" ")[1];
  assert.equal(initial,`GRID ${code} 0 000RACER:NL - - - - - - -`);
  const guest=await connect("join",code,true,"GUEST",true);
  for (const [i,player] of [host,guest].entries())
    assert.equal(await player.read(),`GRID ${code} ${i} 000RACER:NL 010GUEST:NL - - - - - -`);
  guest.socket.close();
  host.socket.close();
});

test("only flag-aware sockets get country codes from the edge", {timeout: 10000}, async () => {
  const host=await connect("host",undefined,true,"HOST",true);
  const initial=await host.read();
  const code=initial.split(" ")[1];
  assert.equal(initial,`GRID ${code} 0 000HOST:NL - - - - - - -`);
  const old=await connect("join",code,true,"OLD");
  assert.equal(await host.read(),`GRID ${code} 0 000HOST:NL 010OLD - - - - - -`);
  assert.equal(await old.read(),`GRID ${code} 1 000HOST 010OLD - - - - - -`);
  old.socket.close();
  host.socket.close();
});

test("named grid, locked picks, host-only start and mid-race join", {timeout: 10000}, async () => {
  const host=await connect("host",undefined,true,"JEFFREY");
  const code=(await host.read()).split(" ")[1];
  assert.equal(await connect("join",code,true,"BAD NAME"),422);
  assert.equal(await connect("join",code,true,"JEFFREY"),422);
  const guest=await connect("join",code,true,"SECOND");
  async function check(roster) {
    for (const [i, player] of [host,guest].entries())
      assert.equal(await player.read(),`GRID ${code} ${i} ${roster} - - - - - -`);
  }
  await check("000JEFFREY 010SECOND");
  guest.socket.send("PICK 02");
  await check("000JEFFREY 002SECOND");
  guest.socket.send("READY 1");
  await check("000JEFFREY 102SECOND");
  guest.socket.send("PICK 71");
  await check("000JEFFREY 102SECOND");
  host.socket.send("READY 1");
  await check("100JEFFREY 102SECOND");
  guest.socket.send("START");
  guest.socket.send("PING");
  await check("100JEFFREY 102SECOND");
  host.socket.send("START");
  const play=await host.read();
  assert.match(play,/^PLAY [a-f0-9]{8}$/);
  assert.equal(await guest.read(),play);
  assert.equal(await connect("join",code,true,"THIRD"),423);
  const token=play.slice(5);
  const input="I "+token+" 00000000 8080808000004000 00000000";
  guest.socket.send(input);
  assert.equal(await host.read(),"1"+input);
  const motion=input+"A_Z-".repeat(320)+"QBAAAAAA";
  host.socket.send(motion);
  assert.equal(await guest.read(),"0"+motion);
  guest.socket.send("STOP "+token);
  for (const player of [host, guest]) assert.equal(await player.read(),"STOP "+token);
  await check("000JEFFREY 002SECOND");
  host.socket.close();
  assert.equal(await guest.read(),"CLOSED");
  guest.socket.close();
});

test("invalid and missing codes, unsupported routes and missing upgrade", async () => {
  assert.equal(await connect("join"), 400);
  assert.equal(await connect("join", "1234567A"), 400);
  assert.equal(await connect("join", "00123456"), 404);
  assert.equal(await connect("anything"), 404);
  assert.equal((await runtime.dispatchFetch("http://localhost/v1/host")).status, 426);
});

test("rooms are isolated, have two seats and close when the host leaves", { timeout: 10000 }, async () => {
  const host = await connect("host");
  const initial = await host.read();
  assert.match(initial, /^ROOM [0-9]{8} H 0 -$/);
  const code = initial.split(" ")[1];
  const other = await connect("host", code);
  const separate = await other.read();
  assert.notEqual(separate, initial);
  const guest = await connect("join", code);
  async function check(ready) {
    assert.equal(await host.read(), `ROOM ${code} H ${ready}`);
    assert.equal(await guest.read(), `ROOM ${code} G ${ready}`);
  }
  await check("0 0");
  assert.equal(await connect("join", code), 409);
  guest.socket.send("READY 1");
  await check("0 1");
  host.socket.send("READY 1");
  await check("1 1");
  guest.socket.send("READY 0");
  await check("1 0");
  guest.socket.close(1000);
  assert.equal(await host.read(), `ROOM ${code} H 1 -`);
  const replacement = await connect("join", code);
  assert.equal(await replacement.read(), `ROOM ${code} G 1 0`);
  await host.read();
  host.socket.close(1000);
  assert.equal(await replacement.read(), "CLOSED");
  replacement.socket.close();
  assert.equal(await connect("join", code), 404);
  other.socket.send("PING");
  assert.equal(await other.read(), separate);
  other.socket.close(1000);
});

test("host starts only after both ready, routes input by seat and stops on disconnect", {timeout: 10000}, async () => {
  const h = await connect("host");
  const code = (await h.read()).split(" ")[1];
  const g = await connect("join",code);
  const both = async () => {await h.read(); await g.read();};
  await both();
  h.socket.send("START");
  h.socket.send("READY 1");
  assert.match(await h.read(), / H 1 0$/);
  await g.read();
  g.socket.send("READY 1");
  await both();
  g.socket.send("START");
  g.socket.send("PING");
  assert.match(await g.read(), / G 1 1$/);
  await h.read();
  h.socket.send("START");
  const play = await h.read();
  assert.match(play,/^PLAY [a-f0-9]{8}$/);
  assert.equal(await g.read(),play);
  const id = play.slice(5);
  const packet = `I ${id} 00000000 80808080ffff4000 00000011`;
  g.socket.send(packet);
  assert.equal(await h.read(),packet);
  g.socket.close(1000);
  assert.equal(await h.read(),"STOP "+id);
  assert.match(await h.read(), / H 0 -$/);
  h.socket.close(1000);
});

test("a guest cannot impersonate the host", { timeout: 10000 }, async () => {
  const host = await connect("host");
  const code = (await host.read()).split(" ")[1];
  const guest = await connect("join", code);
  await host.read();
  const closed = once(guest.socket, "close");
  guest.socket.send("ROOM " + code + " H 1 1");
  assert.equal((await closed)[0], 1008);
  assert.equal(await host.read(), `ROOM ${code} H 0 -`);
  host.socket.close(1000);
});

test("simultaneous guests cannot claim the same seat", { timeout: 10000 }, async () => {
  const host = await connect("host");
  const code = (await host.read()).split(" ")[1];
  const guests = await Promise.all([connect("join", code), connect("join", code)]);
  assert.equal(guests.filter(result => result === 409).length, 1);
  const winner = guests.find(result => result !== 409);
  assert.equal(await winner.read(), `ROOM ${code} G 0 0`);
  winner.socket.close(1000);
  host.socket.close(1000);
});

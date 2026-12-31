// The only public routes allocate a new room or present an invitation.
// Keep invitation codes out of request URLs and access logs.
export default {
  async fetch(request, env) {
    const { pathname } = new URL(request.url);
    if (request.method !== "GET" || !/^\/v[123]\/(host|join)$/.test(pathname))
      return new Response(null, { status: 404 });
    if (request.headers.get("Upgrade")?.toLowerCase() !== "websocket")
      return new Response(null, { status: 426 });
    const source = request.headers.get("CF-Connecting-IP");
    if (source && !(await env.ATTEMPTS.limit({ key: source })).success)
      return new Response(null, { status: 429 });
    const hosting = pathname.endsWith("/host");
    const modes = pathname.startsWith("/v3/");
    const grid = modes || pathname.startsWith("/v2/");
    for (let attempt = 0; attempt < 4; ++attempt) {
      const code = hosting
        ? String(crypto.getRandomValues(new Uint32Array(1))[0] % 100000000).padStart(8, "0")
        : request.headers.get("X-CTTR-Code");
      if (!/^[0-9]{8}$/.test(code)) return new Response(null, { status: 400 });
      const room = env.ROOMS.getByName(modes ? "modes/"+code : grid ? "grid/"+code : code);
      const headers = new Headers(request.headers);
      headers.set("X-CTTR-Code", code);
      // Only trust the edge's coarse location. Never accept a country
      // header supplied by the connecting player.
      headers.delete("X-CTTR-Country");
      const country = request.cf?.country;
      if (grid && headers.get("X-CTTR-Flags") === "1" && /^[A-Z]{2}$/.test(country) && country !== "XX")
        headers.set("X-CTTR-Country", country);
      const result = await room.fetch(request.url, { headers });
      if (!hosting || result.status !== 409) return result;
    }
    return new Response(null, { status: 503 });
  }
};

// One SQLite-backed Durable Object per invitation. The live sockets
// carry all state, including across hibernation. No database or room list.
export class Room {
  constructor(ctx) {
    this.ctx = ctx;
  }

  // V2 rooms use a distinct Durable Object key. Keep the existing two-seat
  // rooms alive while players update. Socket attachments survive hibernation.
  gridMembers() {
    const seats = Array(8).fill(null);
    for (const ws of this.ctx.getWebSockets("grid")) {
      if (ws.readyState !== WebSocket.OPEN) continue;
      const info = ws.deserializeAttachment();
      if (Date.now() - info.seen > (info.continuity && info.match ? 10000 : 65000)) {
        ws.close(4001, "Timed out");
        continue;
      }
      seats[info.slot] = { ws, info };
    }
    const active = seats.filter(Boolean);
    if (!seats[0]) {
      for (const {ws} of active) {
        ws.send("CLOSED");
        ws.close(4000, "Host left");
      }
      seats.fill(null);
    } else if (seats[0].info.match && seats[0].info.size !== active.length) {
      if (!seats[0].info.continuity) this.stopGrid(seats);
      else {
        // Keep the seat assigned at START. An ordered GRID removes the
        // missing input stream on every client, including a lone host.
        seats[0].info.size = active.length;
        seats[0].ws.serializeAttachment(seats[0].info);
        this.publishGrid(seats);
      }
    }
    return seats;
  }

  openGrid(request) {
    const path = new URL(request.url).pathname;
    const host = path.endsWith("/host");
    const seats = this.gridMembers();
    if (!host && !seats[0]) return new Response(null, {status:404});
    const slot = host ? 0 : seats.indexOf(null);
    if (slot < 0 || seats[slot]) return new Response(null, {status:409});
    if (seats[0]?.info.match) return new Response(null, {status:423});
    const continuity = path.startsWith("/v3/") && request.headers.get("X-CTTR-Netplay")==="4";
    if (!host && !!seats[0].info.continuity!==continuity) return new Response(null, {status:426});
    let name = request.headers.get("X-CTTR-Name");
    const taken = () => seats.some(p => p?.info.name === name);
    if (name === null) {
      if (host) name = "HOST";
      else for (let i=2; i<=10; ++i) {
        name = "RACER"+i;
        if (!taken()) break;
      }
    }
    if (!/^[A-Z0-9]{1,8}$/.test(name) || taken()) return new Response(null, {status:422});
    const [client, ws] = Object.values(new WebSocketPair());
    const info = { grid:true, slot, name, continuity, code:request.headers.get("X-CTTR-Code"),
      flags:request.headers.get("X-CTTR-Flags")==="1", country:request.headers.get("X-CTTR-Country"),
      ready:0, driver:slot, car:0, seen:Date.now(), count:0 };
    // V3 rooms are isolated from race-only clients. Keep the single
    // authoritative mode and revision on the host's hibernating socket.
    if (host && path.startsWith("/v3/")) Object.assign(info,{mode:0,revision:0});
    this.ctx.acceptWebSocket(ws, ["grid"]);
    ws.serializeAttachment(info);
    seats[slot] = {ws,info};
    this.publishGrid(seats);
    return new Response(null, {status:101, webSocket:client});
  }

  publishGrid(seats) {
    if (!seats[0]) return;
    const host = seats[0].info;
    const mode = host.mode===undefined ? "" : ` ${host.mode}:${host.revision}`;
    const roster = seats.map(p => p ? ""+p.info.ready+p.info.driver+p.info.car+p.info.name : "-");
    const flagged = roster.map((name,i) => seats[i]?.info.country ? name+":"+seats[i].info.country : name).join(" ");
    const plain = roster.join(" ");
    for (const {ws,info} of seats.filter(Boolean))
      ws.send(`GRID ${info.code} ${info.slot}${mode} ${info.flags ? flagged : plain}`);
  }

  stopGrid(seats) {
    for (const {ws,info} of seats.filter(Boolean)) {
      if (!info.match) continue;
      ws.send("STOP "+info.match);
      delete info.match;
      Object.assign(info, {ready:0, count:0});
      ws.serializeAttachment(info);
    }
    this.publishGrid(seats);
  }

  gridMessage(ws,message) {
    const seats = this.gridMembers();
    const active = seats.filter(Boolean);
    const peer = active.find(p => p.ws === ws);
    if (!peer) return;
    const {info} = peer;
    const now = Date.now();
    if (!info.start || now-info.start>=10000) {
      info.start = now;
      info.count = 0;
    }
    if (++info.count > (info.match ? 450 : 120)) return ws.close(1008,"Too many commands");
    info.seen = now;
    if (typeof message!=="string" || message.length>(info.slot===0 ? 1333 : 45)) return ws.close(1008,"Invalid command");
    if (/^I [0-9a-f]{8} [0-9a-f]{8} [0-9a-f]{16} [0-9a-f]{8}(?:[A-Za-z0-9_-]{1288})?$/.test(message)) {
      if (!info.match || message.slice(2,10)!==info.match) {
        ws.serializeAttachment(info);
        return;
      }
      if (parseInt(message.slice(11,19),16)!==info.next++ ||
          info.next>Math.min(...active.map(p=>p.info.next))+8)
        return ws.close(1008,"Unexpected input");
      ws.serializeAttachment(info);
      for (const other of active) if (other!==peer) other.ws.send(info.seat+message);
      return;
    }
    ws.serializeAttachment(info);
    const host = seats[0].info;
    const modes = host.mode!==undefined;
    const ready = modes ? /^READY [01] [0-9]{1,10}$/.test(message) : /^READY [01]$/.test(message);
    if (modes && /^MODE [0-3]$/.test(message)) {
      if (peer!==seats[0] || host.match || host.mode===Number(message[5])) return;
      host.mode=Number(message[5]);
      ++host.revision;
      for (const {ws,info} of active) {
        info.ready=0;
        ws.serializeAttachment(info);
      }
      this.publishGrid(seats);
    } else if (message==="START") {
      if (info.slot!==0 || info.match || active.length<2 || !active.every(p=>p.info.ready)) return;
      const match = crypto.randomUUID().slice(0,8);
      active.forEach(({ws,info},seat)=>{
        Object.assign(info,{match,seat,size:active.length,next:0,count:0,start:now,seen:now});
        ws.serializeAttachment(info);
        ws.send("PLAY "+match);
      });
    } else if (/^STOP [0-9a-f]{8}$/.test(message)) {
      if (message.slice(5)===info.match && (!info.continuity || peer===seats[0])) this.stopGrid(seats);
    } else if (message==="PING" || /^PICK [0-7][0-2]$/.test(message) || ready) {
      if (ready && !info.match && (!modes || Number(message.slice(8))===host.revision))
        info.ready=Number(message[6]);
      if (message.startsWith("PICK ") && !info.match && !info.ready) {
        info.driver=Number(message[5]);
        info.car=Number(message[6]);
      }
      ws.serializeAttachment(info);
      this.publishGrid(seats);
    } else ws.close(1008,"Invalid command");
  }

  members() {
    const members = {};
    for (const ws of this.ctx.getWebSockets()) {
      if (ws.readyState !== WebSocket.OPEN) continue;
      const info = ws.deserializeAttachment();
      if (Date.now() - info.seen > 65000) {
        ws.close(4001, "Timed out");
        continue;
      }
      members[info.role] = { ws, info };
    }
    if (!members.G && members.H?.info.match) this.finish(members);
    if (!members.H && members.G) {
      members.G.ws.send("CLOSED");
      members.G.ws.close(4000, "Host left");
      delete members.G;
    }
    return members;
  }

  fetch(request) {
    if (!new URL(request.url).pathname.startsWith("/v1/")) return this.openGrid(request);
    const host = new URL(request.url).pathname === "/v1/host";
    const members = this.members();
    if (!host && !members.H) return new Response(null, { status: 404 });
    const role = host ? "H" : "G";
    if (members[role]) return new Response(null, { status: 409 });
    const [client, ws] = Object.values(new WebSocketPair());
    const info = { role, code: request.headers.get("X-CTTR-Code"), ready: 0, seen: Date.now(), count: 0 };
    info.racing = request.headers.get("X-CTTR-Netplay") === "1";
    this.ctx.acceptWebSocket(ws);
    ws.serializeAttachment(info);
    members[role] = { ws, info };
    this.publish(members);
    return new Response(null, { status: 101, webSocket: client });
  }

  publish({ H, G }) {
    if (!H) return;
    for (const peer of G ? [H, G] : [H]) {
      const { role, code } = peer.info;
      peer.ws.send(`ROOM ${code} ${role} ${H.info.ready} ${G?.info.ready ?? "-"}`);
    }
  }

  finish({ H, G }) {
    for (const peer of [H, G]) if (peer?.info.match) {
      peer.ws.send("STOP " + peer.info.match);
      peer.info.ready = 0;
      peer.info.count = 0;
      delete peer.info.match;
      peer.ws.serializeAttachment(peer.info);
    }
  }

  webSocketMessage(ws, message) {
    if (ws.deserializeAttachment()?.grid) return this.gridMessage(ws,message);
    const members = this.members();
    const info = ws.deserializeAttachment();
    if (members[info.role]?.ws !== ws) return;
    const { H, G } = members;
    const peer = info.role === "H" ? G : H;
    const input = typeof message === "string" && /^I [0-9a-f]{8} [0-9a-f]{8} [0-9a-f]{16} [0-9a-f]{8}$/.test(message);
    if (!input && !["PING", "READY 0", "READY 1", "START"].includes(message) &&
        !(typeof message === "string" && /^STOP [0-9a-f]{8}$/.test(message))) {
      ws.close(1008, "Invalid command");
      return;
    }
    if (Date.now() - info.start >= 10000 || !info.start) {
      info.start = Date.now();
      info.count = 0;
    }
    if (++info.count > (info.match ? 450 : 30)) {
      ws.close(1008, "Too many commands");
      return;
    }
    info.seen = Date.now();
    // Even ignored commands consume the control budget.
    if (!input) ws.serializeAttachment(info);
    if (input) {
      // One numbered, 30 Hz pad stream per seat. No video, save data or
      // arbitrary peer commands. Reject stale or out-of-order input.
      if (!info.match || !peer || message.slice(2, 10) !== info.match) {
        ws.serializeAttachment(info);
        return;
      }
      if (parseInt(message.slice(11, 19), 16) !== info.next++) {
        ws.close(1008, "Unexpected input");
        return;
      }
      ws.serializeAttachment(info);
      peer.ws.send(message);
      return;
    }
    if (message === "START") {
      if (info.role !== "H" || !H.info.ready || !G?.info.ready || info.match) return;
      if (!G.info.racing || !H.info.racing) {
        ws.send("UPDATE");
        return;
      }
      const id = crypto.randomUUID().slice(0, 8);
      for (const side of [H, G]) {
        Object.assign(side.info, { match: id, next: 0, count: 0, start: info.seen, seen: info.seen });
        side.ws.serializeAttachment(side.info);
        side.ws.send("PLAY " + id);
      }
      return;
    }
    if (message.startsWith("STOP ")) {
      if (message.slice(5) !== info.match) return;
      this.finish(members);
      this.publish(members);
      return;
    }
    if (!info.match && message !== "PING") info.ready = Number(message.at(-1));
    ws.serializeAttachment(info);
    members[info.role].info = info;
    this.publish(members);
  }

  departed(ws) {
    if (ws.deserializeAttachment()?.grid) {
      const seats=this.gridMembers();
      if (!seats[0]?.info.match) this.publishGrid(seats);
    }
    else this.publish(this.members());
  }

  webSocketClose(ws) {
    this.departed(ws);
    ws.close(1000, "Left");
  }

  webSocketError(ws) {
    ws.close(1011, "Connection error");
    this.departed(ws);
  }
}

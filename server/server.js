"use strict";

const fs = require("node:fs");
const path = require("node:path");
const https = require("node:https");
const crypto = require("node:crypto");
const { WebSocket, WebSocketServer } = require("ws");

const MAX_USERS = 10;
const MAX_GROUP_LENGTH = 32;
const MAX_NICK_LENGTH = 24;
const MAX_PASSWORD_LENGTH = 128;
const MAX_VOICE_PACKET = 1276;
const MAX_VOICE_PACKETS_PER_SECOND = 70;

function cleanGroupName(value) {
  if (typeof value !== "string") return null;
  const name = value.trim();
  if (!name || name.length > MAX_GROUP_LENGTH || !/^[A-Za-z0-9 _-]+$/.test(name)) {
    return null;
  }
  return name;
}

function cleanNickname(value) {
  if (typeof value !== "string") return null;
  const nickname = value.trim();
  if (!nickname || nickname.length > MAX_NICK_LENGTH ||
      /[\u0000-\u001f\u007f]/.test(nickname)) return null;
  return nickname;
}

function createGroupStore(storePath) {
  let records = {};
  try {
    records = JSON.parse(fs.readFileSync(storePath, "utf8"));
    if (!records || typeof records !== "object" || Array.isArray(records)) records = {};
  } catch (error) {
    if (error.code !== "ENOENT") throw error;
  }

  function persist() {
    fs.mkdirSync(path.dirname(storePath), { recursive: true });
    const tempPath = storePath + ".tmp";
    fs.writeFileSync(tempPath, JSON.stringify(records, null, 2) + "\n", { mode: 0o600 });
    fs.renameSync(tempPath, storePath);
    try { fs.chmodSync(storePath, 0o600); } catch {}
  }

  function verifyOrCreate(groupName, password, action) {
    const key = groupName.toLowerCase();
    const record = records[key];

    if (action === "create") {
      if (record) {
        return { ok: false, code: "group-exists", created: false };
      }
      if (password.length === 0) {
        records[key] = { displayName: groupName, public: true };
      } else {
        const salt = crypto.randomBytes(16);
        const hash = crypto.scryptSync(password, salt, 32);
        records[key] = { displayName: groupName, public: false, salt: salt.toString("hex"), hash: hash.toString("hex") };
      }
      persist();
      return { ok: true, created: true };
    }

    if (!record) {
      return { ok: false, code: "group-not-found", created: false };
    }

    if (record.public === true) {
      return { ok: true, created: false };
    }

    try {
      const salt = Buffer.from(record.salt, "hex");
      const expected = Buffer.from(record.hash, "hex");
      const actual = crypto.scryptSync(password, salt, 32);
      if (expected.length !== actual.length || !crypto.timingSafeEqual(expected, actual)) {
        return { ok: false, code: "wrong-password", created: false };
      }
      return { ok: true, created: false };
    } catch {
      return { ok: false, code: "wrong-password", created: false };
    }
  }

  return { verifyOrCreate };
}

function createVoiceServer(options = {}) {
  const {
    key,
    cert,
    host = "0.0.0.0",
    port = 8443,
    groupStorePath = path.join(__dirname, "data", "groups.json")
  } = options;

  if (!key || !cert) throw new Error("TLS key and certificate are required.");
  const groupStore = createGroupStore(groupStorePath);
  const rooms = new Map();

  const httpsServer = https.createServer({ key, cert }, (request, response) => {
    if (request.url === "/health") {
      response.writeHead(200, { "content-type": "text/plain; charset=utf-8" });
      response.end("ok\n");
      return;
    }
    response.writeHead(404);
    response.end("not found\n");
  });

  const wss = new WebSocketServer({
    server: httpsServer,
    path: "/voice",
    maxPayload: 4096,
    perMessageDeflate: false
  });

  function sendJson(client, message) {
    if (client.readyState === WebSocket.OPEN) client.send(JSON.stringify(message));
  }

  function memberList(room) {
    return [...room.clients].map(client => ({
      nickname: client.voiceNickname,
      muted: Boolean(client.voiceMuted)
    }));
  }

  function broadcastMembers(room) {
    const members = memberList(room);
    const message = {
      type: "members",
      members,
      count: members.length,
      maxUsers: MAX_USERS
    };
    for (const client of room.clients) sendJson(client, message);
  }

  function detach(client) {
    if (!client.voiceRoom) return;
    const room = client.voiceRoom;
    room.clients.delete(client);
    client.voiceRoom = null;
    if (room.clients.size === 0) rooms.delete(room.key);
    else broadcastMembers(room);
  }

  function reject(client, code, message) {
    sendJson(client, { type: "error", code, message });
    const timer = setTimeout(() => {
      if (client.readyState === WebSocket.OPEN ||
          client.readyState === WebSocket.CONNECTING) client.close(1008, code);
    }, 40);
    timer.unref?.();
  }

  function join(client, payload) {
    if (client.voiceRoom) return reject(client, "already-joined", "You are already in a group.");
    const groupName = cleanGroupName(payload.group);
    const nickname = cleanNickname(payload.nickname);
    const password = payload.password;
    if (!groupName || !nickname ||
        typeof password !== "string" ||
        password.length > MAX_PASSWORD_LENGTH ||
        (password.length > 0 && password.length < 8)) {
      return reject(client, "invalid-join", "Leave the password blank for a public group, or use 8-128 characters.");
    }

    const action = payload.action === "create" ? "create" : "join";
    const auth = groupStore.verifyOrCreate(groupName, password, action);
    if (!auth.ok) {
      const messages = {
        "group-exists": "That group name already exists. Use Join Group instead.",
        "group-not-found": "That group does not exist yet. Use Create Group first.",
        "wrong-password": "That group password is incorrect."
      };
      return reject(client, auth.code || "group-join-failed",
        messages[auth.code] || "Could not open that group.");
    }

    const keyName = groupName.toLowerCase();
    let room = rooms.get(keyName);
    if (!room) {
      room = { key: keyName, name: groupName, clients: new Set() };
      rooms.set(keyName, room);
    }
    if (room.clients.size >= MAX_USERS) {
      return reject(client, "room-full", "This group already has 10 members.");
    }

    client.voiceRoom = room;
    client.voiceId = crypto.randomBytes(16);
    client.voiceNickname = nickname;
    client.voiceMuted = false;
    client.voiceWindowStarted = Date.now();
    client.voiceWindowCount = 0;
    room.clients.add(client);

    const members = memberList(room);
    sendJson(client, {
      type: "joined",
      group: room.name,
      members,
      count: members.length,
      maxUsers: MAX_USERS,
      created: auth.created
    });
    broadcastMembers(room);
  }

  wss.on("connection", client => {
    client.voiceRoom = null;
    client.voiceId = null;
    client.voiceNickname = null;
    client.voiceMuted = false;
    client.voiceWindowStarted = Date.now();
    client.voiceWindowCount = 0;

    const joinTimeout = setTimeout(() => {
      if (!client.voiceRoom) reject(client, "join-timeout", "Send the group join details to connect.");
    }, 10000);
    joinTimeout.unref?.();

    client.on("message", (data, isBinary) => {
      if (isBinary) {
        const room = client.voiceRoom;
        if (!room) return reject(client, "not-joined", "Join a group before sending voice.");
        const packet = Buffer.from(data);
        if (packet.length < 2 || packet.length > MAX_VOICE_PACKET || packet[0] !== 0x01) {
          return reject(client, "invalid-voice", "Invalid voice packet.");
        }

        const now = Date.now();
        if (now - client.voiceWindowStarted >= 1000) {
          client.voiceWindowStarted = now;
          client.voiceWindowCount = 0;
        }
        client.voiceWindowCount += 1;
        if (client.voiceWindowCount > MAX_VOICE_PACKETS_PER_SECOND) {
          return reject(client, "rate-limit", "Voice packet rate limit exceeded.");
        }

        const outgoing = Buffer.concat([Buffer.from([0x01]), client.voiceId, packet.subarray(1)]);
        for (const recipient of room.clients) {
          if (recipient !== client && recipient.readyState === WebSocket.OPEN) {
            recipient.send(outgoing, { binary: true });
          }
        }
        return;
      }

      let payload;
      try {
        payload = JSON.parse(data.toString());
      } catch {
        return reject(client, "invalid-json", "Invalid control message.");
      }

      if (!client.voiceRoom) {
        if (payload.type !== "join") return reject(client, "join-required", "Join a group first.");
        clearTimeout(joinTimeout);
        return join(client, payload);
      }

      if (payload.type === "leave") {
        detach(client);
        client.close(1000, "left-group");
      } else if (payload.type === "member_state") {
        if (typeof payload.muted !== "boolean") {
          return reject(client, "invalid-member-state", "Mute state must be true or false.");
        }
        client.voiceMuted = payload.muted;
        broadcastMembers(client.voiceRoom);
      } else {
        reject(client, "unsupported-message", "Unsupported control message.");
      }
    });

    client.on("close", () => {
      clearTimeout(joinTimeout);
      detach(client);
    });
    client.on("error", () => {
      clearTimeout(joinTimeout);
      detach(client);
    });
  });

  const heartbeat = setInterval(() => {
    for (const client of wss.clients) {
      if (client.isAlive === false) {
        client.terminate();
        continue;
      }
      client.isAlive = false;
      client.ping();
    }
  }, 30000);
  heartbeat.unref?.();
  wss.on("connection", client => {
    client.isAlive = true;
    client.on("pong", () => { client.isAlive = true; });
  });

  return {
    listen() {
      return new Promise((resolve, rejectPromise) => {
        httpsServer.once("error", rejectPromise);
        httpsServer.listen(port, host, () => {
          httpsServer.removeListener("error", rejectPromise);
          resolve(httpsServer.address());
        });
      });
    },
    close() {
      clearInterval(heartbeat);
      for (const client of wss.clients) client.terminate();
      return new Promise(resolve => {
        wss.close(() => httpsServer.close(() => resolve()));
      });
    },
    rooms,
    httpsServer,
    wss
  };
}

if (require.main === module) {
  const certPath = process.env.TLS_CERT;
  const keyPath = process.env.TLS_KEY;
  if (!certPath || !keyPath) {
    console.error("Set TLS_CERT and TLS_KEY to a valid TLS certificate and private key.");
    process.exit(2);
  }

  const server = createVoiceServer({
    cert: fs.readFileSync(certPath),
    key: fs.readFileSync(keyPath),
    host: process.env.HOST || "0.0.0.0",
    port: Number(process.env.PORT || 8443),
    groupStorePath: process.env.GROUPS_FILE || path.join(__dirname, "data", "groups.json")
  });

  server.listen().then(address => {
    console.log("Levi Voice Chat relay listening on " + JSON.stringify(address));
    console.log("Each voice room is capped at " + MAX_USERS + " members; passwords are optional.");
  }).catch(error => {
    console.error(error);
    process.exit(1);
  });

  for (const signal of ["SIGINT", "SIGTERM"]) {
    process.on(signal, () => server.close().finally(() => process.exit(0)));
  }
}

module.exports = { createVoiceServer, MAX_USERS };

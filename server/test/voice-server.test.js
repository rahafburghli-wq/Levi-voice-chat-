"use strict";
const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { spawnSync } = require("node:child_process");
const { WebSocket } = require("ws");
const { createVoiceServer } = require("../server");

function waitForMessage(socket, predicate, timeoutMs = 4000) {
  return new Promise((resolve, reject) => {
    const timer = setTimeout(() => reject(new Error("Timed out waiting for server message")), timeoutMs);
    const handler = (data, isBinary) => {
      if (isBinary) return;
      let message;
      try { message = JSON.parse(data.toString()); } catch { return; }
      if (!predicate(message)) return;
      clearTimeout(timer);
      socket.off("message", handler);
      resolve(message);
    };
    socket.on("message", handler);
  });
}

function connect(url) {
  return new Promise((resolve, reject) => {
    const socket = new WebSocket(url, { rejectUnauthorized: false });
    socket.once("open", () => resolve(socket));
    socket.once("error", reject);
  });
}

async function join(socket, group, password, nickname, action = "join") {
  const resultPromise = waitForMessage(socket, message =>
    message.type === "joined" || message.type === "error");
  socket.send(JSON.stringify({ type: "join", action, group, password, nickname }));
  return resultPromise;
}

test("TLS group relay creates groups, joins only existing groups, relays voice, and enforces 10 users", async t => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), "levi-voice-"));
  const keyPath = path.join(directory, "server.key");
  const certPath = path.join(directory, "server.crt");
  const storePath = path.join(directory, "groups.json");
  const generated = spawnSync("openssl", [
    "req", "-x509", "-newkey", "rsa:2048", "-nodes",
    "-keyout", keyPath, "-out", certPath, "-days", "1",
    "-subj", "/CN=localhost"
  ], { encoding: "utf8" });
  assert.equal(generated.status, 0, generated.stderr);

  const server = createVoiceServer({
    key: fs.readFileSync(keyPath),
    cert: fs.readFileSync(certPath),
    host: "127.0.0.1",
    port: 0,
    groupStorePath: storePath
  });
  const address = await server.listen();
  const url = "wss://127.0.0.1:" + address.port + "/voice";
  const sockets = [];
  t.after(async () => {
    for (const socket of sockets) {
      try { socket.terminate(); } catch {}
    }
    await server.close();
    fs.rmSync(directory, { recursive: true, force: true });
  });

  const first = await connect(url);
  sockets.push(first);
  const firstJoin = await join(first, "Raid Team", "correct-horse-battery", "Player1", "create");
  assert.equal(firstJoin.type, "joined");
  assert.equal(firstJoin.created, true);
  assert.equal(firstJoin.count, 1);
  assert.equal(firstJoin.maxUsers, 10);
  assert.deepEqual(firstJoin.members, [{ nickname: "Player1", muted: false }]);

  const duplicateCreator = await connect(url);
  sockets.push(duplicateCreator);
  const duplicateCreate = await join(duplicateCreator, "Raid Team", "correct-horse-battery", "PlayerDuplicate", "create");
  assert.equal(duplicateCreate.type, "error");
  assert.equal(duplicateCreate.code, "group-exists");

  const missingGroup = await connect(url);
  sockets.push(missingGroup);
  const missingJoin = await join(missingGroup, "No Such Group", "correct-horse-battery", "PlayerMissing", "join");
  assert.equal(missingJoin.type, "error");
  assert.equal(missingJoin.code, "group-not-found");

  const noPassword = await connect(url);
  sockets.push(noPassword);
  const missingProtectedPassword = await join(noPassword, "Raid Team", "", "PlayerNoPassword");
  assert.equal(missingProtectedPassword.type, "error");
  assert.equal(missingProtectedPassword.code, "wrong-password");

  const openCreator = await connect(url);
  sockets.push(openCreator);
  const openCreated = await join(openCreator, "Open Squad", "", "OpenCreator", "create");
  assert.equal(openCreated.type, "joined");
  assert.equal(openCreated.created, true);

  const openMember = await connect(url);
  sockets.push(openMember);
  const openJoined = await join(openMember, "open squad", "", "OpenMember");
  assert.equal(openJoined.type, "joined");
  assert.equal(openJoined.created, false);
  assert.equal(openJoined.count, 2);

  const second = await connect(url);
  sockets.push(second);
  const firstRosterWithSecond = waitForMessage(first, message =>
    message.type === "members" &&
    message.members?.some(member => member.nickname === "Player2"));
  const secondJoin = await join(second, "raid team", "correct-horse-battery", "Player2");
  assert.equal(secondJoin.type, "joined");
  assert.equal(secondJoin.count, 2);
  assert.equal(secondJoin.created, false);
  assert.deepEqual(secondJoin.members, [
    { nickname: "Player1", muted: false },
    { nickname: "Player2", muted: false }
  ]);
  await firstRosterWithSecond;
  const mutedUpdate = waitForMessage(first, message =>
    message.type === "members" &&
    message.members?.some(member => member.nickname === "Player2" && member.muted === true));
  second.send(JSON.stringify({ type: "member_state", muted: true }));
  const mutedRoster = await mutedUpdate;
  assert.equal(mutedRoster.members.find(member => member.nickname === "Player2").muted, true);
  const unmutedUpdate = waitForMessage(first, message =>
    message.type === "members" &&
    message.members?.some(member => member.nickname === "Player2" && member.muted === false));
  second.send(JSON.stringify({ type: "member_state", muted: false }));
  const unmutedRoster = await unmutedUpdate;
  assert.equal(unmutedRoster.members.find(member => member.nickname === "Player2").muted, false);

  const relayed = new Promise((resolve, reject) => {
    const timer = setTimeout(() => reject(new Error("No voice packet was relayed")), 2000);
    second.on("message", (data, isBinary) => {
      if (!isBinary) return;
      clearTimeout(timer);
      resolve(Buffer.from(data));
    });
  });
  first.send(Buffer.from([0x01, 0xA1, 0xA2]), { binary: true });
  const packet = await relayed;
  assert.equal(packet[0], 0x01);
  assert.equal(packet.length, 19);
  assert.deepEqual(packet.subarray(17), Buffer.from([0xA1, 0xA2]));

  const wrong = await connect(url);
  sockets.push(wrong);
  const wrongJoin = await join(wrong, "Raid Team", "incorrect-password", "Intruder");
  assert.equal(wrongJoin.type, "error");
  assert.equal(wrongJoin.code, "wrong-password");

  for (let index = 3; index <= 10; index += 1) {
    const socket = await connect(url);
    sockets.push(socket);
    const result = await join(socket, "Raid Team", "correct-horse-battery", "Player" + index);
    assert.equal(result.type, "joined");
    assert.equal(result.count, index);
  }

  const eleventh = await connect(url);
  sockets.push(eleventh);
  const full = await join(eleventh, "Raid Team", "correct-horse-battery", "Player11");
  assert.equal(full.type, "error");
  assert.equal(full.code, "room-full");
  assert.match(full.message, /10 members/);
});

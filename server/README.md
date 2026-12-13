# Levi Voice Chat relay server

This is the TLS WebSocket relay used by the Android LeviPack. It is separate from Minecraft and must be reachable by every player in a group.

## Requirements
- Node.js 20 or newer
- A public DNS name (recommended)
- A valid TLS certificate and private key for that DNS name
- An internet-accessible TCP port (default `8443`)

## Run it

From this directory:

```sh
npm install
TLS_CERT=/path/to/fullchain.pem TLS_KEY=/path/to/privkey.pem PORT=8443 npm start
```

Open TCP port 8443 in your firewall. The server exposes `/health` for a simple health check and `/voice` for the WebSocket session.

## Group behavior

The first player to join a previously unused group name creates its password record. The server stores only a salted `scrypt` password hash in `data/groups.json`, never the raw password. Later players must use the same password. Group names are case-insensitive.

The active room is removed when its last member leaves, but the password hash remains. Each active room is hard-capped at **10** connected members by the server. An eleventh member receives `room-full` and is disconnected. This limit is not controlled by the clients.

Use a strong group password (at least 8 characters). Anyone who learns the password can join while a slot is available. If a password must be changed, stop the server, remove that group's entry from `data/groups.json`, and restart it. Back up `data/groups.json`; it contains hashes, not plaintext passwords.

## Pin the server certificate in the mod

The mod requires the SHA-256 fingerprint of the exact TLS certificate served to clients. On the server:

```sh
openssl x509 -in /path/to/fullchain.pem -outform DER | sha256sum
```

Copy the 64 hexadecimal characters into the Levi Voice Chat setting **TLS Certificate SHA-256** (remove spaces). If you renew or replace the certificate, update this value on every client. The mod refuses a connection if the certificate fingerprint does not match.

## Voice protocol
- TLS WebSocket transport (`/voice`)
- Opus, mono, 48 kHz, 20 ms frames
- Push-to-talk audio packets only while the PTT button is held
- Group room audio only; no proximity logic or Minecraft position hooks
- Per-group password hash and server-side 10-user maximum
- No group password or administrator credential is printed to server logs

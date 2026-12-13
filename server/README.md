# Levi Voice Chat relay server

This TLS WebSocket relay is used by the Android LeviPack. It is separate from Minecraft and must be reachable by every player in a group.

## Requirements

- Node.js 20 or newer
- A public DNS name (recommended)
- A valid TLS certificate and private key for that DNS name
- An internet-accessible TCP port (default 8443)

## Run it

From this directory, install dependencies and start the relay with your certificate and key:

    npm install
    TLS_CERT=/path/to/fullchain.pem TLS_KEY=/path/to/privkey.pem PORT=8443 npm start

Open TCP port 8443 in your firewall. The server exposes /health and the /voice WebSocket endpoint.

## Create and join behavior

The Android **Create Group** tab sends a create request. The relay reserves a new group name and stores a random salt plus a scrypt password hash in its data file. It refuses the request if that group name already exists.

The **Join Group** tab only joins an existing group. It rejects a name that has not been created, and verifies the password using a timing-safe hash comparison. Group names are case-insensitive.

The active room is removed when its last member leaves, but the password hash remains. Each active room is hard-capped at **10** connected members by the server. An eleventh member receives room-full and is disconnected. This limit is not controlled by the clients.

Use a strong group password (at least 8 characters). Anyone who learns the password can join while a slot is available. To reset a group's password, stop the relay, remove that group's entry from its data file, and restart it. The next Create Group request reserves the name with a new password. The group database contains hashes, not plaintext passwords.

## Pin the server certificate in the mod

Calculate the SHA-256 fingerprint of the leaf certificate in DER form:

    openssl x509 -in /path/to/fullchain.pem -outform DER | sha256sum

Enter the 64 hexadecimal characters into the **TLS certificate SHA-256** field in either group tab. If you renew or replace the certificate, update the pin in both tabs on every client. The mod refuses a connection if the certificate fingerprint does not match.

## Voice protocol

- TLS WebSocket transport at /voice
- Opus, mono, 48 kHz, 20 ms frames
- Push-to-talk audio packets only while the PTT button is held
- Group-room audio only; no proximity logic or Minecraft position hooks
- Per-group password hash and server-side 10-user maximum
- No group password or administrator credential is printed to server logs

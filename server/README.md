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

Open TCP port 8443 in your firewall. The server exposes `/health` and the `/voice` WebSocket endpoint.

## Create and join behavior

The Android **Create Group** tab sends a create request. The relay reserves a new group name and refuses the request if that name already exists. The password is optional:
- With a blank password, the group is public. Anyone who knows the group name can join.
- With a password, the group is protected. Passwords must be 8–128 characters; the relay stores a random salt and a scrypt hash, not the plaintext password.

The **Join Group** tab only joins an existing group. A public group accepts a player who supplies only the group name. A protected group verifies the password using a timing-safe hash comparison. Group names are case-insensitive.

The active room is removed when its last member leaves, but its access setting remains reserved in the group database. Each active room is hard-capped at **10** connected members by the server. An eleventh member receives `room-full` and is disconnected. This limit is not controlled by the clients.

To reset a group's access setting, stop the relay, remove that group's entry from its data file, and restart it. The next **Create Group** request reserves the name again. The group database contains hashes for protected rooms, not plaintext passwords.

## Pin the server certificate in the mod

Calculate the SHA-256 fingerprint of the leaf certificate in DER form:

    openssl x509 -in /path/to/fullchain.pem -outform DER | sha256sum

Enter the 64 hexadecimal characters into the **TLS certificate SHA-256** field in either group tab. If you renew or replace the certificate, update the pin on every client. The mod refuses a connection if the certificate fingerprint does not match.

## Voice protocol

- TLS WebSocket transport at `/voice`
- Opus, mono, 48 kHz, 20 ms frames
- Open microphone audio is sent while unmuted; the MUTE control stops outgoing voice packets
- Group-room audio only; no proximity logic or Minecraft position hooks
- Server-enforced 10-user maximum per group
- No group password or administrator credential is printed to server logs

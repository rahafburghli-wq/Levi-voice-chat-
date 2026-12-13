# Group rooms and relay setup

Levi Voice Chat uses its own TLS WebSocket room relay. The relay is separate from Minecraft; every player in a group connects to the same host and port.

## Create a group

The first player who joins a new group name creates it by supplying a password of 8–128 characters. The server generates a random salt and stores only a scrypt hash. The raw password is not written to the group database or server logs.

Other players enter the same relay host and port, group name (case-insensitive), group password, and their own nickname.

## Ten-user maximum

Every active room is capped at **10** connected clients by the relay. The server rejects the 11th client. The number is not a local client setting and cannot be bypassed by modifying the mod.

## Password reset

Group password records persist after everyone leaves. To reset a group password, stop the relay, remove that group's record from `data/groups.json`, and restart it. The next join creates the new password record.

The first player to create a group name reserves it. Use a hard-to-guess group name and a strong password when the room should be private. Anyone who knows the password can join until all 10 slots are occupied.

## TLS certificate pin

The Android mod requires the SHA-256 fingerprint of the TLS certificate presented by the relay. Calculate it from the leaf certificate in DER form using:

`openssl x509 -in /path/to/fullchain.pem -outform DER | sha256sum`

Enter the 64 hexadecimal characters in the mod's TLS Certificate SHA-256 setting. When the certificate is renewed, update the pin on every client.

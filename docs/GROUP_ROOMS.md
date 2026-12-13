# Group rooms and relay setup

Levi Voice Chat uses its own TLS WebSocket room relay. The relay is separate from Minecraft; every player in a group connects to the same host and port.

## Create Group tab

The creator enters the relay hostname, port, certificate pin, nickname, new group name, and an 8–128 character password. The Create action reserves that name, creates the password hash, and joins the room. If the name already exists, the server refuses to create it again.

## Join Group tab

Other players enter the same relay details, the existing group name, and its password. The Join action refuses unknown group names and incorrect passwords; it never creates a missing group.

Group names are case-insensitive. The relay stores only a random salt and scrypt hash, not the raw password. Password fields are not written into the LeviPack config file.

## Ten-user maximum

Every active room is capped at **10** connected clients by the relay. The server rejects the 11th client. The limit cannot be bypassed by modifying the mod.

## Password reset

Group password records persist after everyone leaves. To reset a group password, stop the relay, remove that group's record from its data file, and restart it. Use Create Group with the same name to reserve it with a new password.

## TLS certificate pin

Calculate the SHA-256 fingerprint of the TLS leaf certificate in DER form:

    openssl x509 -in /path/to/fullchain.pem -outform DER | sha256sum

Enter the 64 hexadecimal characters in the TLS certificate SHA-256 field on both tabs. Update the pin on every client after certificate renewal.

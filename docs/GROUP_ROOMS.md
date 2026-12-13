# Group Rooms and Server Setup

Levi Voice Chat uses password-protected rooms on a Mumble-compatible voice server. It does not create an internet voice server inside Minecraft.

## Room configuration

For each group, a server administrator must create a separate channel and configure:

1. A unique room/channel name.
2. A unique access token used as the group's password.
3. Channel ACL rules that allow users with that token to enter.
4. A channel maximum of **10 users**.

The server enforces the limit. The eleventh user must be rejected even if their client is modified. A client-side display counter is not sufficient.

## How players join

Each player enters the same:
- Server address and port.
- Room/group name.
- Username/nickname.
- Group password/access token.

They connect to the Mumble-compatible server and join that room. Anyone with the correct access token and server access can join, up to the server's ten-member channel limit.

## Security notes

- Use a different access token for each group.
- Do not share a group token publicly.
- Use TLS with normal server certificate validation.
- Never put a server administrator password in the mod configuration.
- Do not store a room token in a public GitHub file, source code, or release description.
- If a group token leaks, revoke it on the server and issue a new one.

## Important limitation

A Mumble access token is not automatically a password field on every server. The server administrator must configure channel ACLs to use the token. If the server cannot enforce a per-channel maximum of 10, it is not configured correctly for the stated group limit.

# Lobby identity signs: WORMHEAD or WA

An idea for showing whether a player, lobby, or listed game is WORMHEAD or
playing plain Worms Armageddon. Only WORMHEAD's own interface can draw the
badge; WA always keeps its existing display.

## Places to mark

### Lobby player list

Each lobby row already carries a 49-byte version blob, including the host's
row and every joining player's row. WORMHEAD currently sends the same blob as
WA 3.8.1. A WORMHEAD marker can be carried by a small unknown version-blob
record or by a distinct build value, then decoded into `LobbyPlayer` and shown
beside the player's nick.

Before implementing, verify that WA tolerates an additional blob record (or
decide that changing the build record is safer). The host's blob rewrite
already preserves unknown records when the result fits `HOST_BLOB_LENGTH`.

### Listed games and rooms

WormNET's `<GAME>` row has no version field: it carries the game name, host
nick, address, flag, joinable/password bits, id, and numeric `Type`. The `Type`
value is currently the fixed country tag plus the two-letter country word.

Options:

- Put a visible marker in a WORMHEAD-hosted game's name. Works in both
  WORMHEAD and WA, changes the visible name, and uses characters from the name.
- Encode a marker in spare `Type` bits if the WormNET server echoes them back
  and WA still reads the country correctly. Keeps names clean, but must be
  verified against the server and WA.
- A WormNET channel/room is shared server infrastructure, not hosted by a
  player, so it cannot itself be WORMHEAD or WA. In the room list, mark the
  games/lobbies inside a channel, or label a channel as containing WORMHEAD
  games.

## Recommended first shape

- Lobby player list: a WORMHEAD badge decoded from a version-blob marker.
- Game/room list: use a safe WormNET-side marker (spare `Type` bits if verified,
  otherwise a name marker).

This is an idea only; no protocol or UI behavior is changed until the WA and
WormNET compatibility details above are checked.

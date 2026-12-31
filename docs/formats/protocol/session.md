# WA.exe 3.8.1's in-game session

The session carries a networked match's commands between the machines.
`wh::protocol::session` follows it (section 10, "What the library does").

By the original game's rules, the session exists only in an online match that
more than one player plays: a host who plays alone has none
([hosting.md](../../design/lobby/hosting.md), section 12). A match with
WORMHEAD rules has one however many play it. The session owns no socket: it
talks to up to 12 framed TCP connections (whose framing is
`wh::protocol::framing`) through their receive, send and close, and it reads
three things of each: whether it is connected, its send backlog and its
channel.

## 1. What the session holds

- The peer count (the participants, host included) and the local slot: 0 on
  the host, the client's number on a client.
- The logic version, the protocol version of every command it encodes and
  decodes.
- At logic version -2 only, a scanner for patched copies of the game.
- The outbound countdown, 100 when the session starts and 50 after each
  drain.
- The outbound queue: a block queue (section 2) of 0x1000 bytes, one block
  per flushed frame.
- For each peer: its inbound queue (a block queue of 0x4000 bytes), its
  80-byte participant record, copied when the session starts (the session
  reads only its logic version), and the last socket error reported for each
  of five kinds, -1 at the start.
- Two scratch buffers: an uncompressed body (1,024 bytes and more) and a
  compressed one (0x407 bytes).
- The frame capacity, 1017 bytes, and the compressor's state, which is
  cleared before each packet.
- The barrier (section 8): its phase (0 idle, 1 armed, 2 waiting), an
  acknowledgement from each peer, and its sequence.
- Each peer's status (13 entries): 1 playing, 0 left cleanly, -1 leaving or
  never there, -2 gone.
- The connections and their count. On the host, connection i serves slot
  i + 1; on a client, connection 0 is the host.
- The packet being sent or received: its 4-byte header, then the body.
- The next outbound sequence number, 1 at the start, and the next sequence
  number expected from each peer, 1 at the start.
- Each peer's leaving countdown, in service ticks (0 none), and its leaving
  reason, kept while the countdown runs.
- Whether the connections are on the game channel, and the host's mask of
  the peers still in the match, -1 at the start.

When the session starts, every status is -1 and those of peers 0 to
count - 1 are 1, every acknowledgement of a present peer is 1, the phase and
the sequence are 0, the sequence numbers 1, and the countdowns and reasons
0. It puts every connection on the game channel (channel 2). When the
session ends, it puts them back on the lobby channel.

## 2. The block queue

Both the outbound queue and the inbound queues are a byte ring with a
capacity, a write offset, a read offset, the newest and oldest blocks and a
count. A block of `size` bytes takes `(size + 11) & ~3`: an 8-byte header
(the size and the link) and the bytes rounded up to four-byte words.

- **Push.** With `write < read` the block goes at `write` if
  `write + stride < read`. Otherwise it goes at `write` if
  `write + stride < capacity`, else at 0 if `stride < read`. Every
  comparison is strict, so the ring never fills exactly. A push that finds no
  room drops the block silently.
- **Pop.** The oldest block leaves; `read` becomes the next block's offset,
  and when no block is left `write`, `read` and the newest are all set to 0.
- **Fill.** `used = write >= read ? write - read : capacity - read + write`,
  and the fill is `used * 100 / capacity`, truncated.

An inbound block holds one command: its id as a 32-bit word, then its
payload.

## 3. The packet

Every packet starts with one little-endian 32-bit word:

```
bits 0-3   the sender's slot
bits 4-7   the type
bits 8-31  data: the sender's sequence number; control: the type's value
```

| Type | Value | Sent by | Meaning |
|---|---|---|---|
| 0 | sequence | anyone | a data packet: the body is one LZSS-compressed run of commands |
| 1 | mask | the host | the peers still in the match, a bit per slot |
| 2 | slot \| sequence << 4 | anyone | a barrier acknowledgement for the peer in bits 8-11 |
| 3 | sequence | anyone | a barrier request |
| 4 | 0 | WORMHEAD | round exchange message (opt-in; ignored when disabled) |

**Sending**: a client sends to connection 0 if peer 0 is present; the host
sends to connection i for every slot i + 1 present. A peer is present when
its status is at least -1.

**Receiving**, with room for a body of 0x407 bytes, so a receive of up to
0x40B bytes on the connection:

- A client receives one message from connection 0, if peer 0 is present. The
  sender is the header's slot, renumbered 0 if it equals the local slot; a
  sender at or above the peer count is dropped.
- The host receives one message from each connection whose slot is present,
  in order, until a data packet arrives. The sender is the connection's slot,
  whatever the header says.
- A packet shorter than 4 bytes is ignored. A control packet is handled
  (below) and the host moves on to the next connection.
- A data packet returns its body and its sender, with the gap
  `sequence - expected` (0 when in order); the expected sequence becomes
  `sequence + 1`. On the host, the whole packet, header unchanged, is then
  sent on to every other connection whose slot is present. A client never
  sends to another client: every packet goes through the host.

**Control packets**:

- Type 1 from the host (sender 0): every peer whose bit is clear and whose
  status is at least -1 leaves with reason 1 (section 7).
- Type 2: if bits 8-11 are the local slot and the rest equal the barrier's
  sequence, the sender's acknowledgement is set.
- Type 3: the acknowledgement `local | 2 << 4 | (sender | value << 4) << 8`
  is sent (to the host, or from the host to every client).

The host does not pass control packets on, so a client's barrier request
reaches only the host, and only the host acknowledges it. So with three
players or more, a client's barrier waits on clients that never answer,
unless they have left. This has not been seen in a running game.

## 4. The frame's way out

**Flush**, with the engine's network queue, arms the barrier (phase 1) and
writes the queue's commands into the uncompressed buffer, within the frame
capacity, with the logic version and stream mode 0. It then pushes the bytes
as one block onto the outbound queue. The commands are taken in order: one
whose block is over 0x40C bytes stops it (the rest stay queued); every other
is encoded into the room left and popped. An encoding the stream does not
carry adds 0; one that does not fit, or any command once the room is exactly
0, adds -1 to the length, so the next command starts one byte earlier.

**Drain**, while blocks wait:

1. It stops if any present peer other than the local one has a send backlog
   of 75 percent or more: `backlog * 100 / 4096`, at least 1 while anything
   is waiting.
2. It joins blocks in order while the total stays within the capacity
   (1017), popping each.
3. It compresses them (`wh::protocol::lzss::compress`) and sends one data
   packet: the header is `local | sequence << 8` with the next outbound
   sequence, which then grows by one.

## 5. The service tick

The service tick runs 50 times a second:

1. On the host, for each slot 1 to count - 1: a peer that is playing (status
   above 0) whose connection is not connected leaves with reason 2. Then the
   mask loses the bit of each peer that is gone (status below -1) and whose
   inbound queue is empty; if the mask changed, it is sent as a type-1 packet
   and kept. On a client: if the host is playing and its connection is not
   connected, the host leaves with reason 2.
2. Each peer's leaving countdown, if running, drops by one; at 0 the peer is
   dropped (section 7) with its kept reason.
3. If blocks wait in the outbound queue and the outbound countdown goes
   below 0 after dropping by one, or the queue is 75 percent full or more,
   the queue drains and the countdown becomes 50.
4. The inbound side is polled.

## 6. The inbound side

**Poll**: while no present peer other than the local one has an inbound
queue 50 percent full or more, receive a data packet into the compressed
buffer. Nothing received ends the poll. Then:

- A gap pushes command 116 {sender, gap} into the sender's queue.
- The body is decompressed (`wh::protocol::lzss::decompress`, at most 1,024
  bytes). If that fails, command 110 {sender, length, the compressed bytes}
  is pushed, its payload `(length + 11) & ~3` bytes.
- Otherwise the commands are decoded with the logic version, stream mode =
  the sender and the decoder's file-format argument = the local slot
  (`commands::Stream` with `mode = sender`, `format_version = local slot`).

**Decode**, from the first byte until the offset reaches the length:

- A decoded command is pushed into the sender's queue, its payload rounded up
  to four-byte words, unless the sender is no longer playing (status 0 or
  below) and the command is not a control command (6, 13, 15, 109 to 112,
  116).
- An opcode the stream does not carry (the decoder returns 0) ends the
  decode: command 111 {sender, length left, the bytes left} is pushed.
- A text too long for the protocol (the decoder returns -2) becomes command
  103 {sender, length left, the bytes left}, pushed by the same rule as a
  decoded command, and the offset moves to the end; the patched-copy
  scanner, if any, reads the bytes.
- A command cut short (the decoder returns -1) is pushed as the decoder left
  it, and the offset moves back one byte, because the -1 is compared as an
  unsigned length. From offset 0 this ends the decode; from later offsets
  the decode reads the previous command's last byte as an opcode, which can
  repeat without end on a crafted body (not seen in a running game).

## 7. Peers leaving

**A peer's state is set** with the peer and a reason. Reason 1 is a peer
missing from the host's mask, reason 2 a lost connection and reason 3 a
clean leave; reason 4 comes from the engine's turn time-out.

1. The local slot is refused.
2. For reason 3 the peer's inbound queue is rebuilt with only its control
   commands (stopping at the first block over 0x40C bytes), and its
   countdown is 50 if the peer's logic version is below 121; for reason 2
   the countdown is 25 on the host and 5 on a client if the peer's version
   is 121 or more; otherwise 0. Command 109 {peer, reason} is pushed into
   the peer's queue.
3. A peer whose status is already below 0 is left as it is.
4. The status becomes 0 for reason 3 and -1 for any other.
5. On a client, for a peer other than the host: the status becomes -2 unless
   the reason is 3, and that is all.
6. On the host, or for the host on a client: a countdown above 0 is kept with
   the reason, and the peer drops when it runs out; with no countdown it drops
   now.

**Dropping** a peer pushes command 109 {peer, 1} into its queue and sets its
status to -2. On the host its connection (slot - 1) closes with the reason;
on a client dropping the host, every other status becomes -2 too, the client's
own included, and connection 0 closes. A close that returns an error is
reported (section 9) with kind 0xFF.

The engine can also ask whether a peer is playing (status above 0), whether
it is in the match (status 0 or above) and, for any peer but the local one,
whether its connection is still connecting. The outbound queue's fill is
its fill as above, or 1 when it holds blocks and the fill rounds to 0.

## 8. Barrier

The barrier answers whether it is still busy:

1. While the outbound queue holds anything or any present peer has a send
   backlog, the phase becomes 1 and the answer is busy.
2. Phase 0: done.
3. Phase 1: every acknowledgement is cleared, the local one set, the sequence
   grows by one and a type-3 request carrying it is sent; phase 2, busy.
4. Phase 2: busy while a present peer's acknowledgement is missing; when all
   are in, phase 0 and done.

## 9. Socket errors

Every receive, relay and send passes its result and WSAGetLastError on, with
its kind: 0 the host's receive, 1 its relay, 2 a client's receive, 3 the
host's send, 4 a client's send. When a match engine exists, a failure with
an error other than 0 and WSAEWOULDBLOCK (10035) that differs from the last
one kept for that slot and kind is kept and reported as command 112 subtype
1: {1, slot, the frame number, error - 10000 as a 16-bit value,
kind}. Without an engine nothing is kept.

## 10. What the library does

`wh::protocol::session` (`code/engine/protocol/include/wh/protocol/session/`)
holds the whole session as values: the queues, the statuses, the sequences,
the countdowns, the barrier. The connections are an interface (`Link`): its
state, its send backlog, receive one message, send one message, close, the
channel. Sockets and clocks stay with the caller, which calls `service()` 50
times a second and `flush()` once a frame. The engine pops the inbound
queues; the rule of whose commands a frame takes (the active team's queue up
to one command 2) stays in the engine because it reads game state.
Socket-error and close reports come out as values for the engine to turn
into command 112; they are kept from `attach_engine()` on, as WA.exe keeps
them once the match has an engine.

`StreamLink` (`stream_link.hh`) is a `Link` over a connection the caller
carries, without its socket: the bytes that arrive are pushed in, the framed
messages and the stream's pongs and wrong-channel notices are taken out, and
the caller says when the connection is lost (its socket error then comes
from every call, after the messages already in). A client's round starts it
from the lobby's stream as the start message left it
(`lobby::Client::hand_over`), and gives the stream back, its kept lobby
messages with it, for the next round's lobby. A message too large for a
receive is dropped with WA.exe's 10035; a link the session closed answers
10038.

Where the library does not do what WA.exe does, each case is one WA.exe
cannot survive or one no WA.exe peer sends:

- A frame flushed into a full outbound queue: WA.exe copies it into a block
  that was never made and crashes; `flush()` drops it and returns false.
- A command that does not fit at the frame's very start: WA.exe's offset
  goes to -1 and the next command is written before its buffer; the library
  stays at 0.
- A command cut short in a received body (decoder -1): WA.exe pushes the
  decoder's partial command and decodes on from one byte back, which can
  repeat without end; the library stops decoding.
- The padding of the blocks pushed for commands 103, 110 and 111, and
  after a chat line's terminator (command 15), is unset in the game's
  packets, since it sends the payload rounded up to four-byte words; the
  library writes zeros.
- Logic version -2's patched-copy scanner is not run.
- The participant records are not kept; only their logic version is, the one
  field the session reads.

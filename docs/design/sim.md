# The simulation

How `wh-sim` (`code/engine/sim`) is built: what it keeps of WA.exe, and what it
does its own way.

## 1. The object model

The objects of wh-sim are not built of classes with virtual handlers. It is
not an entity-component system either: one of those updates one system at a
time, which changes the order of work, the random draws and the collisions,
and with them the sync checksum.

What wh-sim keeps from the game is its **order of work**.
Every kind of object is a plain struct, and its behaviour is free functions
in its own file. The objects form the tree WA.exe keeps them in, and one
composition stage hands each message to each object in WA.exe's order. No
inheritance and no virtual functions among the objects; what they ask of the
turn mode goes through the turn policy's small virtual interfaces (section 10).

## 2. The objects form WA.exe's tree

WA.exe's match is a tree of registered objects: every object but the root
has an owner and sits in its owner's list of children. The manager owns the
teams, a team owns its worms, and so on. `ObjectTree`
(`include/wh/sim/stage/object_tree.hh`) keeps the same tree:

- a new object is appended to its owner's children;
- a removed object, with everything below it, is marked at once, and its
  slot in its owner's list is emptied, not erased, so a walk over the list
  in progress keeps its place (`SlotList`, `stage/slot_list.hh`);
- the empty slots are squeezed out later, keeping the order of the rest, and
  only from a list that had a slot emptied. Indices count the empty slots, and
  an entity's index in the world's lists is part of the stream, so the lists
  keep them exactly as WA.exe does.

The order of the children is WA.exe's order of work, and the sync stream
writes the tree out in the same order.

The tree is one of three structures, each with its own order:

- **The tree** orders the logic. The manager's children at the match's start
  are the landscape entity, event listener 0x19 (which owns every
  projectile, mine, crate, oil drum and scatter effect), the teams with
  their worms, then listeners 0x18 (visual effects), 0x17 (fire) and 0x1B
  (decor). A listener passes a message on only if its id is 98 or more or is
  in the listener's set. Entities never own children and never pass on
  messages FRAME, EXPLOSION or PUSH.
- **The world's entity lists** (one of all entities and 32 by type, slot
  lists like the children) order the physics, the collisions (the first hit
  wins) and every proximity scan. An entity that changes type moves to the
  end of both lists without moving in the tree. Each entity's two indices
  are written to the stream.
- **The registry** finds an object by its two keys (the manager is (0, 20),
  a worm (16 * team + slot, 2)). It orders nothing.

One engine step is:

1. the turn-control messages (127 to 129; crate and weapon drops every 250
   frames);
2. message PRE_PHYSICS, after which the manager runs the world's physics pass over the
   list of all entities;
3. each queued command, sent to the manager;
4. message FRAME, the logic;
5. message ROUND_END_BEGINS when a round is ending;
6. every child list and world list squeezed, the frame counter up by one,
   and the sync point decided.

Messages RENDER, PRODUCE_INPUT and PRESENTATION (drawing, local input, the presentation tick) come
between steps. Of these wh-sim delivers message PRESENTATION itself, once for each of
the display's ticks a step is given.

## 3. The composition stage

WA.exe hands a message to an object by calling its handler, and each handler
decides whether, and when, the object's children get the message. The manager's
per-frame handler passes it on first and then does its own frame work (the wind,
the kill feed). Its turn-start handler does its own work first. Some handlers
pass a message on only in some states.

The stage (`src/stage/stage.hh`) does the same. A kind's handler is a free
function, `receive(object, message, delivery)`:

- `delivery.forward(message)` hands the message to the object's children,
  now. It returns after every object below has handled it, so the work after
  it sees what they did.
- `delivery.send(target, message)` has one object handle a message, now.
- `delivery.spawn(kind)` adds a child of the object's own;
  `delivery.remove_self()` removes it.
- `delivery.context()` is the match-wide state: the world, the random
  generators.

Everything a handler does takes effect when it does it. WA.exe's handlers
see the effects of a message on the next line, so wh-sim's do too. Deferring
a handler's decisions until it returns would run the manager's frame work
before its children's and move random draws from one object to another.

Kinds never call each other. A handler gets its own object, the message and
a `Delivery`, and reaches the rest of the match only through it. The stage
is the only code that visits an object's kind, and it checks when it is
built that every kind has a handler:

```cpp
template <typename T, typename Kind, typename Message, typename Context, typename Observer>
concept ObjectKind = requires(T& object, const Message& message, Delivery<Kind, Message, Context, Observer>& delivery) {
    { receive(object, message, delivery) } -> std::same_as<void>;
};
```

The stage walks an owner's slots by index and reads their number again after
every child, as WA.exe does: a child added during the walk hears the message in
the same walk, and an emptied slot is passed over.

The stage is generic, `Stage<Kind, Message, Context, Observer>`. The match
makes it with the real kinds. The unit tests make it with small test kinds
that write down what they hear, which pins the order of work down without
any game code (`tests/sim/stage/stage_tests.cc`).

## 4. Kinds are plain structs

The kinds are the alternatives of `Kind` (`include/wh/sim/state/match_state.hh`),
each a struct in its own header under `state/`. A kind's struct holds every
value WA.exe writes to the sync stream for it, named after what the code
that uses it does with it.

A kind is a kind of object, not a weapon. WA.exe drives most weapons from
one projectile type plus the weapon's data (speed, fuse, explosion), so
those weapons are entries of the weapon table, with a file of their own only
for behaviour the data does not cover.

## 5. The sync checksum

WA.exe's sync checksum is not a sum of parts, one per object. It is one
rotate-and-add hash over a byte stream (`checksum/sync_stream.hh`,
`checksum/sync_hash.hh`), so each byte's effect depends on every byte before it.
At the start of the match and at every sync point, WA.exe writes the whole match
into that stream: the match data's frame block and random states, the registry
of entity handles, the crate bags, the team and worm records, the wind, and then
the manager's tree of registered objects. Each object is a header (kind tag, 1,
kind tag, two key bytes), its children's blocks, a 0, then 2, a class tag and
the class's data. An entity's data starts with a 0xA8-byte base block holding
its position, speed and physics fields. The checksum the machines compare is
that stream's hash plus the hash of the landscape's collision mask (and of its
art, for logic versions below 33).

So every kind writes WA.exe's bytes for itself, its state holds every value
WA.exe writes, and the objects come in WA.exe's tree order.

## 6. The state is what the instant replay restores

WA.exe rewinds a turn for its instant replay by reading the match back from that
stream and copying back a 0xB94-byte block of the match's data and the
landscape. Playing the turn again from there must give the same turn. So that is
the whole state of the simulation, and wh-sim's match holds exactly it: the
stream's two records, the block, the landscape and the settings.

A little is left out of that stream (`MatchTransient`, and what the objects keep
for their drawing). The rewind of a match by the original's rules
(`wh::sim::reload`) does with it what WA.exe does. The old objects go and new ones
are built from the stream, so what the match counts of them is counted again: the
teams in play, the drowning worms, the crates on the map and the weight of the
shots in flight. The rest stays as the turn left it.

By WORMHEAD's own rules that isn't enough. WA.exe takes its snapshot once the
turn's worm has acted, and by those rules the standings can still move then, or
other teams' worms wait with their turns. Such a match therefore goes back whole,
to a copy of it (`wh::sim::rewind`), and goes on after the instant replay as its
recording plays it.

The state also gives the two strongest tests. WA.exe's own serializer writes a real
match's state, and wh-sim must read it and write the same bytes back. And on
every frame of a real match, wh-sim steps WA.exe's state with the frame's
commands and must arrive at WA.exe's next state
([../testing.md](../testing.md)).

## 7. Where the includes go

- `state/match_state.hh` (the `Kind` list) includes every kind's struct,
  because `std::variant` needs complete types. Those headers hold data only.
- A kind's handler header declares its `receive` with the match's
  `Delivery`, so it includes the match's types; its `.cc` includes its own
  header and what it uses. Changing a kind's behaviour compiles one file
  again; changing its struct compiles the files that include the state.
- The stage's dispatch is the only place that visits `Kind`. A kind's
  operations live in its namespace and are found by argument-dependent
  lookup; the concept makes that contract explicit and checked.

## 8. Why not type erasure

Type erasure gives the same "interface without inheritance" at run time, for
an open set of types. wh-sim's set of kinds is closed and known when it is
compiled, so the variant and the concept give the same checking with no heap
allocation per object, and the whole match stays a value that can be copied:
the instant replay's rewind, snapshots and tests copy it. The design needs
no library at all: `std::variant`, `std::visit` and a concept are standard.

## 9. Testing one kind alone

A handler can be tested with a small tree: the kind under test, the objects
it talks to (or test kinds standing in for them) and a context, then one
message and a look at what changed. The comparisons of whole matches with
WA.exe stay the same: the same setup and commands through wh-sim and through
WA.exe, with every frame's state and every sync checksum compared.

## 10. Turn modes

WA's sequential turn and WORMHEAD's simultaneous turn window are one closed
set of turn modes. `src/turn/turn_policy.hh` declares the turn policy, which
is in three parts. Each part is a virtual interface of its own and names the
operations the shared manager, weapon and worm code asks for:

- `TeamTurnPolicy` (`src/turn/team_turn_policy.hh`), a team's turn state: its
  clock, its retreat, its worm choice and the actions it is blocked from;
- `ShotPolicy` (`src/turn/shot_policy.hh`), the shots' books: shot
  availability and ammo, damage attribution and shot statistics;
- `TurnFlowPolicy` (`src/turn/turn_flow_policy.hh`), the turn's course: its
  start, frame and end, and the manager's messages that move it on.

The match's active rules choose the implementation through
`turn_policy(match)`: the simultaneous policy under the gate that activates
the simultaneous side state (the WORMHEAD logic version, active WORMHEAD rules
and the SIMULTANEOUS turn mode, with either turn end, SETTLE or IMMEDIATE),
and the sequential policy otherwise. A caller names the part it asks:
`turn_policy(match).shots().shot_available(...)`.

`SequentialTurnPolicy` holds WA's one-team turn as its three parts
(`src/turn/sequential_team_turn_policy.cc`, `sequential_shot_policy.cc` and
`sequential_turn_flow_policy.cc`, which has its timeout, retreat and messages).
`SimultaneousTurnPolicy` holds the simultaneous window the same way
(`src/turn/simultaneous_team_turn_policy.cc`, `simultaneous_shot_policy.cc`
with its damage and shot accounting, and `simultaneous_turn_flow_policy.cc`
with the window's frame and its manager messages), over the per-team side state
in `src/turn/simultaneous_turns.cc`. While no window is open the simultaneous
parts of a team's turn state and of the turn's course answer with the
sequential part they hold. Both modes say a worm's queued reaction line at the
turn's end through `src/turn/queued_reaction.cc`. Shared weapon and object code
uses the shot policy's attack source binding and scope operations rather than
naming simultaneous state. Each mode is a stateless implementation of
`TurnPolicy`, held as a static singleton: a WA match selects the sequential
policy and steps exactly as before.

With the Immediate turn end each team of the simultaneous window has a clock of
its own, and in a networked match a gate stands before every turn
(`src/match/round_gate.cc`): the turn starts at command `OPEN_ROUND`. In such a
match every object draws from random numbers of its own
(`src/match/object_random.cc`), Low Gravity and Damage x2 are their team's own
(`src/teams/team_effects.cc`), and a round has a longest time. Why, and who
opens the round, is in [recording-stage.md](recording-stage.md), section 3.

## 11. Rising water

A scheme's WORMHEAD rules may give the water a schedule: after how many turns
it first rises, every how many turns it rises again, and by how many pixels
(`WormheadRisingWaterRule`). `src/manager/rising_water.cc` plays it in both
turn modes and with both turn ends.

- **When.** Between two turns the manager asks whether a rise is due, just
  before it raises sudden death's water. The turns are the manager's own
  count: a round of simultaneous turns is one turn, and a turn that places a
  worm is none. The water rises once between two turns at most.
  `MatchState::scheduled_rises` counts the rises so far. It is rule state beside
  WA's stream: the reload puts it back, and it is in the checksum of a match
  with this rule and of no other.
- **How.** A rise is the message `WATER_RISE`, as sudden death's is, and takes
  a second. With Settle the next turn waits for it. With Immediate the next
  turn starts while the water rises. A match that waits at its gate stands
  still, so there the water rises as the round opens: in every player's
  recording, and again in the play-out.
- **Beside the original's rises.** The schedule comes on top of sudden death's
  rise and the Nuclear Test's. When a rise starts while another still goes on,
  the original game drops what is left of the first. With this rule the two
  go on as one, because an Immediate turn doesn't wait for the water to stop:
  in the longer of the times they have left, in whole seconds. The water
  stops at the map's top.

How a match is set up is in [setup.md](setup.md), and its sound in
[audio.md](audio.md).

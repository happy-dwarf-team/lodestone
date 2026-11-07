# The game's trade links, as Lodestone uses them

All of this is for EU4 1.37.5. The names below are our own. Offsets are the same on the Steam and
the GOG build unless a line says otherwise. `symbols.toml` holds what differs by build, and
`src/game_trade.cpp` holds the rest.

## Layout

- **A node's definition** (0xE8 bytes) lives in the trade node database. It has the list of nodes
  that feed it at +0x80, its links at +0x98, its index at +0xD8, its depth at +0xE0 and the `end`
  flag from the data at +0xE5.
- **A link** (0x78 bytes) has its key (the target's name) at +0x10, the target at +0x30, its index
  at +0x38, its path at +0x40 (a doubly linked list of provinces: head, tail, count), the curve the
  map draws at +0x58 and its distance at +0x70.
- **A node's running state** (0x138 bytes) sits in an array in the trade manager, at the node's
  index. It has the countries' entries at +0x10, the flags of the links someone has discovered at
  +0x70, the steering share of each link at +0x88, the definition at +0xA8, the node's own value at
  +0xB4 and what it received last month at +0xF0.
- **A country's entry** (0xC0 bytes) holds the merchant's link at +0xA8, as an index into the node's
  links. Nothing else keeps a copy of it.
- **The trade manager** lies in the game's root object. It has the nodes sorted by depth at +0x28
  and the list of ends at +0x70.

Index 0 is the game's null node; real nodes start at 1.

## What a month does

The trade manager's monthly update clears every node, which also sizes the steering shares and the
discovered flags from the definition's links. It then updates each node, walks trade power
upstream from the ends, and finishes the nodes in depth order, so a node has received all its value
before it pushes on. A node pushes once per link and adds one line to the target's list of what it
received, whatever the value.

The list of ends is filled from the `end` flags only when it is empty.

## What a turn does

Lodestone turns links at the start of the monthly update, so the month runs on the new links and
the sizes above come right by themselves.

1. The game's own call adds the new link and the node to the other node's feed list.
2. The new link takes the old link's path, curve and distance, and walks them the other way.
3. The old link leaves its node, and that node leaves the other's feed list.
4. Both nodes' links go in `Graph::outgoing` order, and the merchants' indices follow their links.
   A merchant whose link left the node steers down the first link.
5. Once for the month: the `end` flags from the links, the list of ends emptied, the depths, the
   distances, the sorted nodes, and the map's route objects cleared.

The map draws a route from the curve only, so a reversed curve is the same arrow turned round. A
path in the data does not always end at the target's location (70 of 159 links do not), so the
reversed path is the same list of provinces walked the other way, not a route of its own.

A route object keeps a pointer into a link array, so the objects must go in the same step as the
links. The map builds them again when it finds none. The game's map randomizer makes the same calls
in the same order.

The game recurses over the links with no guard when it computes depths and when it searches
downstream, so a cycle overflows the stack. `Graph::can_change` refuses any change that makes one.

An end of the data never gains a link: a merchant at an end has no link to steer down in the base
game, and a save has to stay valid there.

## Saves and sessions

Links are not in a save, but what each node received is, one entry per link with the source and the
value. A save therefore says which way every link pointed in its last month. At a session's start
Lodestone reads the links from the data, works out the turned ones from those entries and applies
them without touching the merchants' indices, which the save holds in the same `Graph::outgoing`
order, apart from the ones the last section sets back to 0.

Lodestone stays out of ironman, multiplayer and a hosted game with no other player yet. The last
one is not in anvil-game's flag: a player who joins gets the data's links, so a host alone must not
turn any.

A game reset builds the database anew from the files, so a new session starts from the data's links,
and no pointer of an old session stays valid.

## A save without Lodestone

A save made with Lodestone has to load in the game without it. Most of that is free: the first
monthly update sizes the arrays from the data's links. One thing is not. The game's window for a
trade node reads the player's merchant link with no bounds check, and only the monthly update
brings an index past the end back to 0. A node that gained links can hold such an index.

So Lodestone hooks the writing of a node. For a node whose links differ from the data it writes:

- no merchant index past the data's links: those merchants are written on link 0;
- one steering share per link of the data, an even split that the next month recomputes.

The node is put back right after, on the main thread. The price: a merchant on a link the node
only has while it is turned comes back on the first link after a load.

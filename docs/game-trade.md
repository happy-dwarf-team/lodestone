# The game's trade links, as Lodestone uses them

All of this is for EU4 1.37.5. The names below are our own. Offsets are the same on the Steam and
the GOG build unless a line says otherwise. `symbols.toml` holds what differs by build, and
`src/game_trade.cpp` holds the rest, and `src/game_estimate.cpp` the estimate's.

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

In more detail, from the disassembly of the update on the Steam build, it runs in this order:

1. It zeroes two per-node counters and counts the guns of the fleets on privateering and on trade
   protection missions into them.
2. It updates the trading posts downstream of each node.
3. It clears every node (the step that sizes the arrays above).
4. It updates every node: the value from its provinces, the trade power of provinces, fleets and
   caravans, and the links the countries have discovered.
5. It walks trade power upstream from the ends, recursively.
6. It finishes every node in depth order: steering, retention and the push of value down the links.
7. It pays every node's income: the countries' trade income and privateers' spoils, which arrive
   with the next payment, an opinion malus toward privateers and the income text on the map.

The game calls it once a month, from its monthly update, before the provinces and the countries.
Running it again leaves no stale state, because step 3 clears what the last run left. Step 7 is
different: a second run pays income a second time, so code that calls the update for an estimate
has to keep step 7 from paying.

## What a turn does

Lodestone turns links at the start of the monthly update, so the month runs on the new links and
the sizes above come right by themselves.

1. The game's own call adds the new link and the node to the other node's feed list.
2. The new link takes the old link's path, curve and distance, and walks them the other way.
3. The old link leaves its node, and that node leaves the other's feed list.
4. Both nodes' links go in `Graph::outgoing` order, and the merchants' indices follow their links.
   A merchant whose link left the node steers down the first link.
5. Once for the changes: the `end` flags from the links, the list of ends emptied, the depths, the
   distances, the sorted nodes, and the map's route objects cleared.

The monthly update is a plain function, and other code may call it outside the month's tick, for
example to estimate a month's trade for a tooltip. Lodestone turns links only on the first call in
a game month. The game's own call comes as a month ends and still reads that month's date, so a
session's start month has its call ahead of it: a game loaded on 11 November turns its first link
as November ends. If a call for an estimate comes before the game's own call in a month, the
month's turn happens then instead, before the estimate runs, and the game's call turns nothing.
A turn depends on the nodes' own values, which come from their provinces, and an estimate
changes trade power, not those values, so only the days between the two calls make a difference.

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

## The income estimate

The layouts and steps here come from europagiga's Accurate Trade Estimates (MIT), which is for
Steam. We checked the paying step against the disassembly, and found the GOG addresses: the row's
tooltip, the node's update and the paying step disassemble the same on both builds apart from
addresses.

The tooltip of a row in a fleet's Protect Trade or Privateer list asks the node for the income
before and after the fleet's power. The node answers from itself alone: it ignores what happens
downstream, collectors, steering and spoils. Lodestone answers instead with two runs of the
monthly update:

1. The fleet carries a stand-in mission to the hovered node, of the list's kind. The update counts
   it there as it counts a real fleet, and its own mission drops out. Its time in port starts
   today for the run, because a fleet long in port has no power and one sent out is at sea.
2. The fleet as it is.

Step 7 of the update, the paying step, is replaced during both runs by its arithmetic alone: the
income of each country in each node and the privateers' spoils, written to the same fields the
window reads, with no payment, no opinion change and no text on the map. The function that adds
income to a country's next payment is hooked as well, and pays nothing during the runs.

Before the first run Lodestone copies the nodes' running state: the node array, each node's
country entries, steering shares and received values. After the second it writes back the values,
if the runs left every one of those buffers where it was. The state is then what the month's
update left, as if nobody had asked. Without that step, the original's, it is today's recompute.

Only values go back, never containers. The update rebuilds two containers in each country entry
(`+0x60` and `+0x78`: two pointers and a size each) and two vectors in each node (`+0x28` and
`+0x70`) in new heap buffers. Writing their old pointers back hands the game buffers it has freed,
and the next update frees them again: the game exits with no crash report at the second estimate.
Those fields stay as the runs left them. A changed value elsewhere that looks like a heap pointer
(aligned, near the node array, not two ints with a low 0) blocks the whole put back, unless it
points into one of the buffers above both before and after; the state is then today's recompute.

The log line of each estimate has a hash of the values (without those containers) before, after
the runs and now, and the offsets that changed. In the lab's test the hash after the put back was
the hash before at every estimate, the first after a load included.

The runs go through the update's entry, so Lodestone's own hook sees them. It passes them on
without turning links and without counting them for the month's gate. Results are kept per fleet,
node and list for the day.

The runs may write outside the nodes too: the guns counted in step 1, the trading posts of step 2,
anything else the update keeps in countries or fleets. Those are recomputed by the next month's
update, but code that reads them between two months may see today's values after an estimate.

So an estimate is not free of side effects. In the lab's pair (the same 1444 save and seed, with and
without hovering two rows on the 14th of three months) the random stream, every link turned and
every trade node in the save of 1 January 1445 were the same, but one country's transfer-home
bonus was not (0.100 without hovering, 0.000 with). The game recomputes that bonus every day from
the trade data. It probably reads the containers the put back leaves as the runs rebuilt them. The
setting stays off by default and the plugin single-player.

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

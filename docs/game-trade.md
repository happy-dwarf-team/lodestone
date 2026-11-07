# The game's trade links, as Lodestone uses them

All of this is for EU4 1.37.5. Names come from `eu4.pdb` of the GOG build; addresses of the
Steam build were matched to it by code. Offsets are the same on both builds unless a line says
otherwise. `symbols.toml` holds what differs by build, and `src/game_trade.cpp` holds the rest.

## Layout

- **Definitions** (`CTradeNodeDefinition`, 0xE8 bytes) live in `CTradeNodeDatabase`. A definition
  has `_IncomingLinks` at +0x80 (vector of pointers), `_OutGoingLinks` at +0x98 (vector of
  `STradeNodeOutGoingLink`), `_nIndex` at +0xD8, `_nDepth` at +0xE0 and `_bIsEndNode` at +0xE5.
- **A link** (`STradeNodeOutGoingLink`, 0x78 bytes) has its key (the target's name) at +0x10,
  `_pDefinition` at +0x30, `_nIndex` at +0x38, `_Path` at +0x40 (doubly linked list of provinces:
  head, tail, count), `_RouteCurveControlPoints` at +0x58 and `_vDistance` at +0x70.
- **Nodes** (`CTradeNode`, 0x138 bytes) sit in `CTradeManager._Nodes`, at their index. A node has
  the countries' `CTradePower` array at +0x10, `_OutgoingDiscovered` at +0x70, `_SteerPower` at
  +0x88, `_pDefinition` at +0xA8, `_vLocalValue` at +0xB4 and `_Incoming` at +0xF0.
- **A country's power** (`CTradePower`, 0xC0 bytes) holds `_nSteerTo` at +0xA8: an index into the
  node's links. Merchants keep no other copy of it.
- **The manager** (`CTradeManager`, at root+0x2198) has `_DepthSortedNodes` at +0x28 and `_Ends`
  at +0x70.

Index 0 is the game's null node; real nodes start at 1.

## What a month does

`CTradeManager::MonthlyUpdate` clears every node, which also sizes `_SteerPower` and
`_OutgoingDiscovered` from the definition's links. It then runs `CTradeNode::MonthlyUpdate`,
walks trade power upstream from the ends, and runs `CTradeNode::MonthlyUpdateFinalize` in depth
order, so a node has received all its value before it pushes on. `PushValue` appends one
`CIncomingValue` to the target per link, whatever the value.

`_Ends` is filled from `_bIsEndNode` only when it is empty.

## What a turn does

Lodestone turns links at the start of `MonthlyUpdate`, so the month runs on the new links and
the sizes above come right by themselves.

1. `AddOutgoingConnection(to, from)` adds the new link and `to` to `from`'s incoming list.
2. The new link takes the old link's path, curve and distance, and walks them the other way.
3. The old link leaves `from`'s links, and `from` leaves `to`'s incoming list.
4. Both nodes' links go in `Graph::outgoing` order, and `_nSteerTo` follows its link. A merchant
   whose link left the node steers down the first link.
5. Once for the month: `_bIsEndNode` from the links, `_Ends` emptied, `UpdateDepth`,
   `UpdateDistances`, `SortNodes`, and `ClearTradeRouteObjects`.

The map draws a route from the curve only, so a reversed curve is the same arrow turned round. A
path in the data does not always end at the target's location (70 of 159 links do not), so the
reversed path is the same list of provinces walked the other way, not a route of its own.

`CTradeRouteObject` keeps a pointer into a link array, so the objects must go in the same step as
the links. `CEU3GraphicalMap::UpdateTradeRoutes` builds them again when it finds none. `MapRandomizeTrade`
uses the same order of calls.

`CTradeNodeDefinition::UpdateDepth` and `CTradeNode::FindNodeDownStream` recurse over the links
with no guard, so a cycle overflows the stack. `Graph::can_change` refuses any change that makes
one.

## Saves and sessions

Links are not in a save, but `incoming` is, one entry per link with `from` and the value. A save
therefore says which way every link pointed in its last month. At a session's start Lodestone
reads the links from the data, works out the turned ones from `_Incoming` and applies them
without touching `_nSteerTo`, which the save holds in the same `Graph::outgoing` order.

`CEU4Application::ResetGame` builds the database anew from the files, so a new session starts from
the data's links, and no pointer of an old session stays valid.

A save loads without Lodestone. `CalculateSteering` sends an index past the end of the links back
to 0, and the first monthly update sizes the arrays from the data's links.

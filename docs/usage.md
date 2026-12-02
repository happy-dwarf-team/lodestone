# Using Lodestone

For a player who wants to know when a trade link turns, what the settings change and what happens
to saves. The overview is in the [README](../README.md). What the code touches in the game is in
[game-trade.md](game-trade.md).

## When does a trade link turn?

Once a month, before the game moves the month's trade value, Lodestone compares the two ends of
each link. It compares their own trade value: the sum of what their provinces produce.

| Rule | Default | Setting |
| --- | --- | --- |
| A link turns when its upstream end has at least this many times the value of its downstream end | 1.5 | `flip_ratio` |
| It turns back below this ratio | 1.2 | `revert_ratio` |
| A node with less own value has no say | 1 ducat | `min_value` |
| Most links that change in one month | 1 | `max_changes_per_month` |
| Months before a link can change again | 24 | `cooldown_months` |
| Most links turned at once | 8 | `max_flipped` |

A link does not turn if it would:

- make a loop,
- leave a node with no way out,
- give an end node of the base game a way out.

The game does the rest. Value, steering, merchants, the AI, the map's arrows and the node window all
read the same links.

## What stays as in the base game?

- There is one network for all goods.
- Nodes stay where the game has them.
- A merchant always steers out of its node. If its link turns away, it steers down the node's first
  remaining link.

## What does the income estimate show?

It is experimental and off by default (`estimates`). With **Real income in the fleet mission lists**
on, hover a node in a fleet's Protect Trade or Privateer list. The tooltip shows your whole monthly
trade income and privateer spoils, without and with that fleet there. The game's own number looks at
the hovered node alone.

Lodestone gets the number from two runs of the game's monthly trade update: one with the fleet on
the mission, one without. During these runs:

- nobody is paid,
- links do not turn.

Afterwards the trade nodes' values are put back as they were.

This is a port of Accurate Trade Estimates from
[europagiga](https://gitlab.com/gugepingping/europagiga) by guge, under its MIT license.

## Which settings are there?

| Setting | Default | What it does |
| --- | --- | --- |
| `enabled` | on | **Turn trade links**: the off switch |
| `flip_ratio` | 1.5 | Turn a link at this ratio of its two ends' value |
| `revert_ratio` | 1.2 | Turn it back below this ratio |
| `cooldown_months` | 24 | Months between two changes of a link |
| `max_flipped` | 8 | Most links turned at once |
| `max_changes_per_month` | 1 | Most changes in one month |
| `min_value` | 1.0 | Least own value for a node to count |
| `log_flows` | off | One line per turned link in `anvil.log` each month |
| `estimates` | off | The income estimate |

## How do I turn it off?

- **During a campaign:** switch off **Turn trade links** in Anvil's settings. Every turned link
  goes back at the next month.
- **For good:** disable or remove the plugin in Anvil. It writes nothing to the game's files.

## Does it work in ironman and multiplayer?

No. Lodestone is single-player only. It has `affects_gameplay = true`, so Anvil suspends it in
ironman and multiplayer. It also stays out of a hosted game with no other player yet.

It adds no game files, so it does not change the game's checksum.

## What happens to my saves?

- A save needs nothing extra. The game already writes which node pushed value to which. Lodestone
  reads the turned links from that when the save loads.
- A save made with Lodestone loads without it. The links are then back to the base game's, and a
  merchant may steer down another link than before.
- A merchant on a link that only exists while it is turned comes back on the node's first link
  after any load.

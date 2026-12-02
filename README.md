# Lodestone

An [Anvil](https://github.com/happy-dwarf-team/anvil) plugin for Europa Universalis IV 1.37.5 that
makes trade links turn during a campaign. In the base game every link points the way its designers
drew it. Here a link turns when its upstream node is much richer than its downstream one, and turns
back when that stops being true. Single-player only.

## Requirements

- EU4 1.37.5 on Windows x64: Steam, or GOG 1.37.5.2.
- Anvil 1.13 or newer.

## What it does

- Once a month, before the game moves the month's trade value, Lodestone compares the two ends of
  each link by their own trade value, the sum of what their provinces produce.
- A link turns when its upstream end has at least 1.5 times the value of its downstream end. It
  goes back below 1.2 times.
- A node with less than 1 ducat of its own value has no say.
- By default at most one link changes in a month, a link changes at most once in 24 months, and at
  most 8 links are turned at once.
- A link does not turn if it would make a loop, leave a node with no way out, or give an end node
  of the base game a way out.
- The game does the rest: value, steering, merchants, the AI, the map's arrows and the node window
  all read the same links.

## The income estimate (experimental, off by default)

With **Real income in the fleet mission lists** on, the tooltip of a node in a fleet's Protect
Trade and Privateer lists shows your whole monthly trade income and privateer spoils without and
with that fleet there. The game's own number looks at the hovered node alone.

Lodestone gets its number from two runs of the game's monthly trade update: one with the fleet on
the mission, one without. Nobody is paid during these runs and links do not turn in them.
Afterwards the trade nodes' values are put back as they were.

This is a port of Accurate Trade Estimates from
[europagiga](https://gitlab.com/gugepingping/europagiga) by guge, under its MIT license.

## Settings

| Setting | Default | |
| --- | --- | --- |
| `enabled` | on | Turn trade links |
| `flip_ratio` | 1.5 | Turn a link at this ratio of its two ends' value |
| `revert_ratio` | 1.2 | Turn it back below this ratio |
| `cooldown_months` | 24 | Months between two changes of a link |
| `max_flipped` | 8 | Most links turned at once |
| `max_changes_per_month` | 1 | Most changes in one month |
| `min_value` | 1.0 | Least own value for a node to count |
| `log_flows` | off | One line per turned link in `anvil.log` each month |
| `estimates` | off | The income estimate above |

To turn it off during a campaign, switch off **Turn trade links** (`enabled`) in Anvil's settings:
every turned link goes back at the next month. To turn it off for good, disable or remove the
plugin in Anvil. It writes nothing to the game's files.

## Limitations

- **Single-player only.** `affects_gameplay = true`, so Anvil suspends Lodestone in ironman and
  multiplayer. Lodestone also stays out of a hosted game with no other player yet. It adds no game
  files, so it does not change the game's checksum.
- **Saves.** A save needs nothing extra: the game already writes which node pushed value to which,
  and Lodestone reads the turned links from that when the save loads. A save made with Lodestone
  loads without it; links are then back to the base game's, and a merchant may steer down another
  link than before. A merchant on a link that only exists while it is turned comes back on the
  node's first link after any load.
- **What stays as in the base game.** There is one network for all goods, and nodes stay where the
  game has them. A merchant always steers out of its node; if its link turns away, it steers down
  the node's first remaining link.

## What was tested

Lodestone is not released yet. It ran 13 years of a vanilla campaign (1444 to 1458) and 5 years
from 1719 on Steam without a crash, and a short test on GOG, with saves and loads. Trade value
stays balanced on the game's own numbers. Its balance has not been played by a person. The research
behind it is in the lab, in `docs/dynamic-trade-research.md`.

## Building

Windows x64, Visual Studio 2022 or its Build Tools with C++ and CMake 3.25 or newer.

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DEU4_EXE="<path to eu4.exe>" -DEU4_DIR="<game folder>"
cmake --build build --config Release
ctest --test-dir build -C Release
cmake --build build --config Release --target lodestone-check
```

[docs/game-trade.md](docs/game-trade.md) explains what Lodestone touches in the game.

## License

[MIT](LICENSE). The income estimate is a port of europagiga's Accurate Trade Estimates
(MIT, guge). Not affiliated with Paradox Interactive.

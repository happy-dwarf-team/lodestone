# Lodestone

An [Anvil](https://github.com/happy-dwarf-team/anvil) plugin for Europa Universalis IV 1.37.5
(Windows x64, Steam, and GOG 1.37.5.2) that makes trade links turn during a campaign. In the base
game every link points the way its designers drew it. Here a link turns when its upstream node
is much richer than its downstream one, and turns back when that stops being true.

**Status: a first working version.** It ran 13 years of a vanilla campaign (1444 to 1458) and 5 years from 1719 on
Steam without a crash, and a short test on GOG, with saves and loads. Trade value stays balanced
on the game's own numbers. It is not released, and its balance has not been played by a person.
The research behind it is in the lab, in `docs/dynamic-trade-research.md`.

## What it does

- Once a month, before the game moves the month's trade value, Lodestone compares the two ends of
  each link by their own trade value, the sum of what their provinces produce.
- A link turns when its upstream end has at least 1.5 times the value of its downstream end. It
  goes back below 1.2 times.
- A node with less than 1 ducat of its own value has no say.
- By default at most one link changes in a month, a link changes at most once in 24 months, and at
  most 8 links are turned at once.
- A link that would make a loop, leave a node with no way out, or give an end node of the base
  game a way out, does not turn.
- The game does the rest: value, steering, merchants, the AI, the map's arrows and the node window
  all read the same links.

## What it does not do

There is one network for all goods, and nodes stay where the game has them. A merchant always
steers out of its node, as in the base game. If its link turns away it steers down the node's
first remaining link.

## Modes and saves

- Single-player only. `affects_gameplay = true`, so Anvil suspends Lodestone in ironman and
  multiplayer. Lodestone also stays out of a hosted game with no other player yet.
- It adds no game files, so it does not change the game's checksum.
- A save needs nothing extra: the game already writes which node pushed value to which, and
  Lodestone reads the turned links from that when the save loads.
- A save made with Lodestone loads without it. Links are then back to the base game's, and a
  merchant may steer down another link than before. A merchant on a link that only exists while it
  is turned comes back on the node's first link after any load.

## Turning it off

- **In the game:** switch off **Turn trade links** in Anvil's settings. Every turned link goes
  back at the next month.
- **For good:** disable or remove the plugin in Anvil. It writes nothing to the game's files.

## Settings

| Setting | Default | |
| --- | --- | --- |
| `enabled` | on | The off switch above |
| `flip_ratio` | 1.5 | Turn a link at this ratio of its two ends' value |
| `revert_ratio` | 1.2 | Turn it back below this ratio |
| `cooldown_months` | 24 | Months between two changes of a link |
| `max_flipped` | 8 | Most links turned at once |
| `max_changes_per_month` | 1 | Most changes in one month |
| `min_value` | 1.0 | Least own value for a node to count |
| `log_flows` | off | One line per turned link in `anvil.log` each month |

## Requirements

EU4 1.37.5 (Steam, or GOG 1.37.5.2) and Anvil 1.13.0 or newer.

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

[MIT](LICENSE). Not affiliated with Paradox Interactive.

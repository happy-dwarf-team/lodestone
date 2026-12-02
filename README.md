# Lodestone

An [Anvil](https://github.com/happy-dwarf-team/anvil) plugin for Europa Universalis IV 1.37.5 that
makes trade links turn during a campaign. In the base game every link points the way its designers
drew it. Here a link turns when its upstream node is much richer than its downstream one, and turns
back when that stops being true.

**Rules, settings and details: [docs/usage.md](docs/usage.md).**

## What you get

- Once a month a link turns when its upstream end has at least 1.5 times the value of its
  downstream end, and goes back below 1.2 times.
- At most one change a month, at most once in 24 months per link, at most 8 links turned at once.
- No loops and no dead ends; the game's AI, merchants and map read the turned links.
- An experimental income estimate in the fleet mission lists (off by default).

## Requirements

- EU4 1.37.5 on Windows x64: Steam, or GOG 1.37.5.2.
- Anvil 1.13 or newer.
- Not released yet ([what was tested](docs/testing.md)).

## Install

Copy the release's `lodestone/` folder into `<EU4>/anvil/plugins/`
([installing plugins](https://anvil.happydwarf.dev/docs/install-plugins/)).

## Limitations

- Single-player only: it changes the game (`affects_gameplay = true`), so Anvil suspends it in
  ironman and multiplayer ([details](docs/usage.md#does-it-work-in-ironman-and-multiplayer)).
- A save made with it loads without it, with the base game's links
  ([saves](docs/usage.md#what-happens-to-my-saves)).
- Its balance has not been played by a person.

## Help

Ask in `#help-and-bugs` on the team's [Discord server](https://discord.happydwarf.dev/), or open a
[bug report](https://github.com/happy-dwarf-team/lodestone/issues/new?template=bug_report.yml) with
`anvil/anvil.log` of that start.

## Building

Windows x64, Visual Studio 2022 or its Build Tools with C++ and CMake 3.25 or newer.

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DEU4_EXE="<path to eu4.exe>" -DEU4_DIR="<game folder>"
cmake --build build --config Release
ctest --test-dir build -C Release
cmake --build build --config Release --target lodestone-check
```

[CONTRIBUTING.md](CONTRIBUTING.md) has the checks; [docs/game-trade.md](docs/game-trade.md)
explains what Lodestone touches in the game.

## Thanks

The income estimate is a port of Accurate Trade Estimates from
[europagiga](https://gitlab.com/gugepingping/europagiga) by guge, under its MIT license.

## License

[MIT](LICENSE). The income estimate is a port of europagiga's Accurate Trade Estimates
(MIT, guge). Not affiliated with Paradox Interactive.

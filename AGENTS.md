# Lodestone: repository rules

- An Anvil plugin that changes the simulation: trade links turn during a campaign. It has
  `affects_gameplay = true` and must stay single-player. It is a separate plugin because a
  Bellows module may not change what the game computes.
- [docs/game-trade.md](docs/game-trade.md) says what the code touches in the game. Every game
  offset stays in `src/game_trade.cpp`, `src/game_estimate.cpp` or `symbols.toml`; `src/model.*`
  knows no game address, so `ctest` tests the rules without the game.
- Never let a change create a cycle: the game recurses over the links without a guard.
- [CONTRIBUTING.md](CONTRIBUTING.md) lists the title types, the required checks and
  `symbols.toml` with its lock. Run the build, `ctest` and the `lodestone-check` target on both
  builds before finishing a change; CI runs the first two.
- Our own work: Mare Liberum (`rdavislee/eu4-per-good-trade`) is an inspiration for the idea at
  most. Take no code, data, text, images or addresses from it. Addresses come from `eu4.exe`.
- The income estimate (`src/game_estimate.*`) is a port of europagiga's Accurate Trade
  Estimates, which is MIT: keep its copyright line in `LICENSE` and the credit in `README.md`.
- English in code and docs. Do not imply affiliation with Paradox Interactive.
- The agent owns the pull request flow: it works on a branch with Conventional Commits,
  pushes it and opens the PR as a draft. Once ready (green CI, the change tested as above,
  no blocking review findings, not put on hold by the user) it marks the PR ready and
  squash-merges it; GitHub does not allow auto-merge on a draft. Pull requests from other
  contributors get a review and a recommendation; the maintainer decides on merging them.
  Do not bypass CI or branch protection, and do not change repository settings beyond what
  auto-merge needs.

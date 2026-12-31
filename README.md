# season-simulator

A config-driven Monte Carlo sports season simulator written in C++17. A single unified `season-simulator` executable simulates regular seasons across different leagues—including generic win/loss leagues, Club Soccer, NHL, and NFL—controlled entirely through built-in presets, an inline `Settings` section in the schedule file, or an external `key=value` config file.

---

## Features

- **Unified Config-Driven Engine**: Control standings points, record-bucket labels, game simulation models, overtime/shootout resolution stages, tiebreakers, and output tables without subclassing.
- **Built-in League Presets**: `base`, `clubsoccer` (`soccer`), `nhl` (`hockey`), and `nfl`.
- **Flexible Game Simulation**:
  - **Fixed Weights (`fixed_weights`)**: Discrete outcome probabilities for win/loss or win/loss/tie models.
  - **Poisson (`poisson`)**: Expected goals from team offense/defense vs. league scoring rate, with configurable home advantage and zero-games/zero-goal safety guards.
  - **Pythagorean / Log5 (`pythagorean`)**: Team-strength win probability computed from points for/against (configurable exponent) or manual `rating=<val>` overrides, combined via Log5 + home advantage.
  - **Normal Score + Touchdowns (`normal`)**: Gaussian score draws (offense/defense mean + configurable `normal_stddev`, clamped `>= 0`) with optional NFL touchdowns derived as `floor(points / 7)` (`derive_touchdowns=true`).
  - **Staged Overtime & Shootout Resolution**: Ordered tie-resolution stages when regulation ends tied (e.g., NHL 5-minute OT with `40% / 40% / 20%` home/away/shootout weights, followed by a `50% / 50%` shootout), supporting asymmetric home/away splits, `counts_goals` flags (OT goals count toward GF/GA; shootout winners do not), and Log5/Pythagorean `strength_scaled=true` mode (keeps `continue` weight fixed while scaling the home/away decision pool by team strength).
- **Full Composable Tiebreaker Engine**:
  - **Club Soccer**: 2-team H2H (or multi-team mini-table) → GD → GF → Wins → GD+Shutouts.
  - **NHL**: Points% → RW → ROW → Total Wins → official NHL H2H with the odd-game home-drop rule (`head_to_head_nhl`) → GD → GF.
  - **NFL**: Complete 12-step division and wild-card tiebreaker lists (H2H including 3+-team wild-card sweeps, Division%, Common Games% with min-4 wild-card variant, Conference%, SOV, SOS, Combined PF+PA Conference/League Ranks, Net Points in Common/Conf/All, Net Touchdowns) with official `nfl_eliminate_and_restart` semantics and division-first reduction for multi-team wild-card ties.
  - Configurable final fallback (`coin_flip` via seeded RNG or deterministic `alphabetical`).
- **Config-Driven Postseason & Priors**:
  - Configurable division/conference/wild-card qualification, first-round byes for non-power-of-2 brackets (e.g., 7-team NFL conferences), reseeding vs. fixed brackets, per-round best-of-N series with home patterns (`2-2-1-1-1`, `HHAAHAH`, etc.), neutral-site championship finals, and playoff-specific OT overrides (never ending in a tie).
  - Partially played `Postseason` game parsing to advance active playoff series mid-tournament.
  - Weighted `Preseason` game strength priors (`preseason_weight`) that inform team ratings without affecting regular-season standings.
- **Deterministic Seeding & Multi-Threading**: Pass `--seed <n>` and `--threads <N>` for lock-free parallel Monte Carlo runs with deterministic per-worker derived seeds.
- **CSV & Structured JSON Output**: Emit CSV tables or a single RFC-8259 JSON document (`--format json`) to `stdout` or `--output <file>`.
- **Catch2 Test Suite**: Unit and end-to-end acceptance tests integrated via CMake `CTest`.

---

## Building & Testing

### Prerequisites
- CMake 3.16+
- A C++17 compiler (GCC, Clang, or MSVC)
- Catch2 v3 (detected via `find_package(Catch2 3)` if installed, or fetched automatically via CMake `FetchContent`)

### Configure, Build, and Run Tests

Using Ninja (or Makefiles):
```bash
cmake -G Ninja -S . -B build-test -DCMAKE_BUILD_TYPE=Release
cmake --build build-test
ctest --test-dir build-test --output-on-failure
```

Using Visual Studio (Windows multi-config):
```powershell
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

---

## CLI Usage

```
season-simulator <schedule.txt> <runs> [--preset <name>] [--config <file>] [--seed <n>] [--threads <N>] [--format csv|json] [--output <file>]
```

| Argument / Flag | Description |
| :--- | :--- |
| `<schedule.txt>` | Path to the league schedule file (may include an inline `Settings` section). |
| `<runs>` | Number of Monte Carlo simulation runs (`>= 1`). |
| `--preset <name>` | Apply a built-in league preset (`base`, `clubsoccer`, `nhl`, `nfl`). |
| `--config <file>` | Load an external `key=value` configuration file. |
| `--seed <n>` | Seed the PRNG (`std::mt19937`) for reproducible output (deterministic across both single- and multi-threaded runs). |
| `--threads <N>` | Number of worker threads (`>= 1`) for parallel Monte Carlo execution. |
| `--format csv\|json` | Output format: `csv` tables (default) or a single structured `json` document. |
| `--output <file>` | Write simulation output to `<file>` instead of `stdout`. |
| `-h`, `--help` | Print usage and exit. |

### Configuration Precedence
Settings are applied in the following order (later items override earlier ones):
1. Default `base` preset
2. Inline `Settings` section inside `<schedule.txt>` (where `preset=<name>` resets to that preset and `config=<path>` loads an external file relative to the schedule)
3. CLI `--preset <name>`
4. CLI `--config <file>` and other CLI flags (`--format`)

### Quick Examples
```bash
# Generic win/loss simulation
season-simulator sample_input.txt 10000 --seed 42

# NFL preset (W-L-T buckets, 2% tie rate)
season-simulator sample_input.txt 10000 --preset nfl --seed 42

# Club Soccer preset (Poisson goals, 3-1-0 points, tiebreakers & finish-position odds)
season-simulator sample_clubsoccer.txt 10000 --preset clubsoccer --seed 42

# NHL schedule with external config override written to a file
season-simulator nhl_schedule.txt 10000 --config custom_nhl.cfg --seed 42 --output results.csv

# Multi-threaded JSON output
season-simulator sample_clubsoccer.txt 100000 --preset clubsoccer --threads 4 --format json --seed 42 --output results.json
```

---

## Schedule File Format

Schedule files are plain text divided into named sections. Blank lines are ignored.

```text
Settings
preset=nhl
home_advantage=1.05

Conferences
Eastern
Western

Divisions
Eastern,Atlantic
Western,Central

Teams
Atlantic,Bruins
Atlantic,Leafs
Central,Stars
Central,Avalanche

Season
Leafs,Bruins,2,3,OT
Avalanche,Stars,1,2,SO
Bruins,Stars
Leafs,Avalanche,N
```

### Section Rules
- **`Settings`** *(optional)*: Zero-dependency `key=value` lines (supports `#` comments). Uses the exact same syntax as external `--config` files.
- **`Conferences`** *(optional)*: One conference name per line.
- **`Divisions`** *(optional)*: Either `DivisionName` (no conferences) or `ConferenceName,DivisionName`.
- **`Teams`**: Either `TeamName` (no divisions) or `DivisionName,TeamName`. An optional trailing `rating=<number>` token sets a manual team rating (e.g., `Atlantic,Bruins,rating=0.65`).
- **`Season`**:
  - **Future game**: `Away,Home`
  - **Played game**: `Away,Home,AwayPts,HomePts`
  - **Extra positional columns** (controlled by `extra_game_columns`):
    - `extra_game_columns=finish` (NHL): `Away,Home,AwayPts,HomePts,Finish` where `Finish` is `REG` (default), `OT`, or `SO`.
    - `extra_game_columns=touchdowns` (NFL): `Away,Home,AwayPts,HomePts,AwayTD,HomeTD`.
  - **Neutral-site games**: Append `,N` or `,neutral` to any played or future game line (e.g., `Away,Home,N` or `Away,Home,20,21,2,3,N`) to disable home advantage for that game.
- **`Preseason`** *(optional)*: Played preseason games (`Away,Home,AwayPts,HomePts[,N]`). Blended into team offense/defense and Pythagorean strength via `preseason_weight` (default `0.0`); never counts toward standings or regular-season PPG.
- **`Postseason`** *(optional)*: Already-played playoff games (`Away,Home,AwayPts,HomePts[,Finish][,N]`). Consumed in order to advance active playoff series when simulating mid-playoffs; when empty, the entire postseason is simulated from regular-season standings.

---

## Built-in Presets

| Preset | Aliases | Outcome Points | Record Labels | Sim Model | Extra Columns | Tie Resolution | Position Table |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **`base`** | `default`, `winloss` | `REG_WIN=1` | `W-L` | `fixed_weights` (`0.5,0.5`) | `none` | None | Off |
| **`nfl`** | — | `REG_WIN=2, TIE=1` | `W-L[-T]` | `fixed_weights` (`0.49,0.49,0.02`) | `touchdowns` | None (ties allowed) | Off |
| **`clubsoccer`** | `soccer` | `REG_WIN=3, TIE=1` | `points` | `poisson` | `none` | None (draws allowed) | On |
| **`nhl`** | `hockey` | `RW/OTW/SOW=2, OTL/SOL=1` | `points` | `poisson` | `finish` (`REG`/`OT`/`SO`) | OT (`0.40/0.40/0.20`, counts goals) → SO (`0.50/0.50/0.00`, no goal added) | On |

---

## Configuration Reference (`Settings` & `.cfg` Files)

All keys are case-insensitive, whitespace around `=` is trimmed, and `#` begins a comment.

### General & Input
| Key | Values | Description |
| :--- | :--- | :--- |
| `preset` | `base`, `nfl`, `clubsoccer`, `nhl` | Resets settings to a built-in league preset. |
| `config` | `<path>` | Loads another `key=value` file (relative paths resolve against the current file's directory). |
| `extra_game_columns` | `none`, `finish`, `touchdowns` | Positional columns expected after `AwayPts,HomePts` on played games. |
| `preseason_weight` | float `>= 0` | Strength-prior weight for `Preseason` games (default `0.0`; `0.0` ignores preseason). |

### Outcome Points & Standings
Tracked outcome types: `REG_WIN` (`win`/`w`), `REG_LOSS` (`loss`/`l`), `TIE` (`draw`/`t`), `OT_WIN` (`otw`), `OT_LOSS` (`otl`), `SO_WIN` (`sow`), `SO_LOSS` (`sol`).

| Key | Values | Description |
| :--- | :--- | :--- |
| `points.<outcome>` | unsigned int | Standings points awarded for that outcome (e.g., `points.reg_win=3`, `points.ot_loss=1`). |
| `record_labels` | `win_loss`, `win_loss_tie`, `points` | Column header style for the record distribution table. |
| `primary_key` | `points`, `points_pct` | Primary sort metric when ordering standings. |

### Game Simulation & Staged Tie Resolution
| Key | Values | Description |
| :--- | :--- | :--- |
| `sim_model` | `fixed_weights`, `poisson`, `pythagorean`, `normal` | Regulation simulation model. |
| `fixed_weights` | `h,a` or `h,a,t` | Outcome weights for `fixed_weights` (and optional tie rate for `pythagorean`). |
| `home_advantage` | float `> 0` | Home multiplier for `poisson`/`normal` means and Log5 odds bias for `pythagorean` (disabled on neutral-site games; default `1.0`). |
| `pythagorean_exponent` | float `> 0` | Exponent for Pythagorean team strength (default `2.37`). |
| `normal_stddev` | float `> 0` | Score standard deviation for `normal` model (default `10.5`). |
| `derive_touchdowns` | `true\|false` | Derive touchdowns as `floor(points / 7)` under `normal` model (default `true` in `nfl` preset). |
| `tie_stage.<N>` | `name,h,a,c,WIN_OUT,LOSS_OUT[,counts_goals=bool][,strength_scaled=bool]` | 1-indexed tie-resolution stage run when regulation ends tied. `h`, `a`, `c` are weights for home win, away win, and continuing to the next stage (or ending in a `TIE` after the last stage). When `strength_scaled=true`, `c` remains fixed and `h + a` is split via Log5 team strength adjusted by the stage's `h/a` ratio. |
| `tie_stages` | `none` | Clears all regular-season tie-resolution stages. |
| `playoff_tie_stage.<N>` | same as `tie_stage.<N>` | Playoff-specific tie-resolution override (e.g., NHL continuous OT with no shootout). |

#### Example: NHL Custom Strength-Scaled Overtime & Asymmetric Shootout
```ini
Settings
preset=nhl
home_advantage=1.04
tie_stage.1=overtime,0.42,0.38,0.20,OT_WIN,OT_LOSS,counts_goals=true,strength_scaled=true
tie_stage.2=shootout,0.52,0.48,0.00,SO_WIN,SO_LOSS,counts_goals=false,strength_scaled=false
```

#### Example: NFL Normal Score + Touchdowns Simulation
```ini
Settings
preset=nfl
sim_model=normal
normal_stddev=10.5
home_advantage=1.05
derive_touchdowns=true
output_position_buckets=true
```

### Tiebreakers & Output
| Key | Values | Description |
| :--- | :--- | :--- |
| `tiebreakers` | comma-separated list or `none` | Ordered tiebreaker rules: `head_to_head` (`h2h`), `head_to_head_nhl` (`h2h_nhl`), `points_pct`, `regulation_wins` (`rw`), `regulation_and_ot_wins` (`row`), `total_wins` (`wins`), `goal_diff` (`gd`), `goals_for` (`gf` / `points_for` / `pf`), `goals_against` (`ga` / `points_against` / `pa` — fewest allowed), `net_points` (`pd`), `net_touchdowns` (`net_td`), `shutouts`, `gd_plus_shutouts`, `division_win_pct` (`div_pct`), `common_games_win_pct` (`common_pct`), `common_games_win_pct_min4` (`common_pct_min4`), `conference_win_pct` (`conf_pct`), `strength_of_victory` (`sov`), `strength_of_schedule` (`sos`), `combined_pf_pa_conf_rank` (`conf_pf_pa_rank`), `combined_pf_pa_league_rank` (`league_pf_pa_rank`), `net_points_common`, `net_points_conference`. |
| `wildcard_tiebreakers` | comma-separated list or `none` | Separate tiebreaker list used when breaking multi-division / wild-card ties under `nfl_eliminate_and_restart`. |
| `multi_team_tie_mode` | `simultaneous`, `nfl_eliminate_and_restart` | Simultaneous sorting vs. NFL eliminate-and-restart (reverts to step 1 on partial elimination and reduces intra-division clubs first in wild-card ties). |
| `two_team_only_h2h` | `true\|false` | When `true`, `head_to_head` only applies to 2-team ties (matches Club Soccer rules). |
| `final_fallback` | `coin_flip`, `alphabetical` | Tiebreaker fallback when all configured rules remain equal. |
| `output_record_buckets` | `true\|false` | Emit record/points distribution table. |
| `output_position_buckets` | `true\|false` | Emit league-wide (or per-division) finish-position probability table(s). |
| `output_playoff_odds` | `true\|false` | Emit playoff seeding and round-by-round advancement + championship tables (auto-enabled when playoffs are enabled). |
| `output_format` | `csv`, `json` | Output format (`csv` tables or structured `json` document). |
| `threads` | unsigned int `>= 1` | Number of worker threads for parallel Monte Carlo execution (default `1`). |

### Postseason / Playoffs
| Key | Values | Description |
| :--- | :--- | :--- |
| `playoffs_enabled` (`playoffs`) | `true\|false` | Enable postseason qualification, bracket simulation, and playoff odds output. |
| `playoff_qualifiers_per_division` | unsigned int | Top teams qualifying from each division (e.g., `1` for NFL, `3` for NHL; `0` for conference/league-wide seeding). |
| `playoff_wildcards` | unsigned int | Wild-card teams qualifying per conference (or league-wide if no conferences). |
| `playoff_teams` | unsigned int | Total qualifiers per conference/league when `playoff_qualifiers_per_division=0`. |
| `playoff_div_winners_top_seeds` | `true\|false` | Seed division winners ahead of other qualifiers/wild cards (default `true`). |
| `playoff_reseed` | `true\|false` | Reseed highest vs. lowest remaining seed each round (`true` for NFL, `false` for fixed brackets like NHL/NBA). |
| `playoff_series_lengths` | comma-separated odd ints | Best-of-N per round (e.g., `1,1,1,1` for NFL, `7,7,7,7` for NHL, `3,5,7,7` for MLB; last value repeats). |
| `playoff_home_pattern` | `2-2-1-1-1` or `HHAAHAH`/`N` | Default home-advantage sequence (`H`=higher seed hosts, `A`=lower seed hosts, `N`=neutral). |
| `playoff_home_pattern.<N>` | same as above | 1-indexed per-round home-pattern override. |
| `playoff_neutral_final` | `true\|false` | Play all games of the final championship round at a neutral site (`true` in `nfl` preset). |

#### Example: NFL Playoffs + Preseason Prior
```ini
Settings
preset=nfl
sim_model=normal
preseason_weight=0.25
playoffs_enabled=true
```

---

## Project Layout

```text
season-simulator/
├── CMakeLists.txt
├── libs/
│   ├── CMakeLists.txt
│   └── common/               # Core library (RAII models, LeagueConfig, CLI parser, simulator)
├── projects/
│   └── season-simulator/     # Unified CLI executable
└── tests/
    ├── CMakeLists.txt
    ├── unit/                 # Catch2 unit tests (team, game, division/conference, config, CLI, simulator)
    └── acceptance/           # Catch2 end-to-end CLI regression tests (base, clubsoccer, nfl, nhl)
```

---

## Roadmap

- **Milestone 1 (Complete)**: Catch2 v3 unit & acceptance baseline test suite.
- **Milestone 2 (Complete)**: RAII core modernization, `LeagueConfig` + zero-dependency `key=value` parser, built-in presets (`base`, `clubsoccer`, `nhl`, `nfl`), staged OT/SO simulation, unified `season-simulator` CLI, and retirement of legacy subclasses.
- **Milestone 3 (Complete)**: Full composable tiebreaker engine (NHL odd-game home-drop H2H, complete 12-step NFL division & wild-card tiebreakers with `nfl_eliminate_and_restart`), `pythagorean` and `normal` (+ `floor(points / 7)` TDs) regulation models, and Log5/Pythagorean strength-scaled OT/SO weights.
- **Milestone 4 (Complete)**: Config-driven postseason engine (division/conference/wild-card qualification, first-round byes, reseeding, per-round best-of-N series with home patterns & neutral-site finals, playoff OT overrides), partially played `Postseason` parsing, and weighted `Preseason` strength priors.
- **Milestone 5 (Complete)**: Structured JSON output (`--format json`) and deterministic multi-threaded Monte Carlo execution (`--threads <N>`).

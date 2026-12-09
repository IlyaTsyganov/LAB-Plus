# LAB Plus

**Explore DOOM Eternal beyond what you can normally see.**

LAB Plus is a free Windows tool for DOOM Eternal that helps you explore levels, visualize hidden geometry, track movement, analyze combat and practice speedrunning.

Everything in one customizable interface.

[**Download Latest Release**](https://github.com/IlyaTsyganov/LAB-Plus/releases/latest) • [**Wiki**](https://github.com/IlyaTsyganov/LAB-Plus/wiki) • [**Report an Issue**](https://github.com/IlyaTsyganov/LAB-Plus/issues)

## Features

- **Collision Viewer** — See collision geometry, triggers and invisible walls directly in the game.
- **Movement Tools** — Track your speed, visualize movement and practice routes.
- **Combat Information** — Monitor enemy health, active encounters, equipment cooldowns and other useful information.
- **Level Exploration** — Inspect hidden objects, record paths and compare level geometry.
- **Checkpoint Manager** — Organize and reload supported checkpoints for easier practice.
- **Visual Customization** — Adjust overlay colors, visibility and other visual settings.

LAB Plus supports multiple versions of DOOM Eternal. Feature availability may vary depending on the game version.

### Console toggle binds

Binary settings use the engine's normal cvar toggle syntax:

```text
bind x "toggle labplus_viewer_show"
bind f "toggle labplus_viewer_fill"
bind v "toggle labplus_speedometer_sign_vertical"
bind r "toggle labplus_record"
```

All 25 existing binary controls are exposed, including Filled/Outlines mode,
research recording and the four binary speedometer controls. Use the preferred
names printed by `labplus_commands_list`. Short binary setting names such as
`labplus_viewer` are synchronized cvar aliases, so `bind x "toggle labplus_viewer"`
also works. `labplus_encounters` retains its encounter-list command behavior;
use `labplus_encounters_show` to toggle that HUD.
See the [complete list of binary cvars and short aliases](docs/console-toggle-binds.md).

Native cvar creation is audited for all 22 supported retail builds, including
1.1. A guarded command fallback remains for unavailable or modified ABIs and
accepts explicit setting values. The list describes each setting and its range.
For native cvars, `toggle` is a separate engine command placed before the cvar
name; cvar value completion offers `0` and `1`.
See [the cvar ABI audit](docs/validation/cvar-factory-profiles.json).

## Download & Installation

1. Download the latest Windows release from the [Releases page](https://github.com/IlyaTsyganov/LAB-Plus/releases/latest).
2. Extract the ZIP archive into a folder.
3. Run `LABPlus.exe`.
4. Follow the [installation guide](https://github.com/IlyaTsyganov/LAB-Plus/wiki/Installation-and-first-launch) to complete the initial setup and launch DOOM Eternal through LAB Plus.

**Requirements:** Windows 64-bit, .NET 10 Desktop Runtime (x64) and Microsoft Edge WebView2 Runtime.

### Important: Internet Access Restriction

LAB Plus requires an enabled Windows Firewall rule that blocks DOOM Eternal from accessing the internet. **Without this rule, LAB Plus will refuse to launch the game.**

This restriction is intentional. It is designed to discourage misuse of the software in online or competitive environments and to help ensure that LAB Plus remains a tool for offline research, learning and speedrunning practice.

The firewall rule can be configured using DESRU. See the [installation guide](https://github.com/IlyaTsyganov/LAB-Plus/wiki/Installation-and-first-launch) for instructions.

## Need Help?

Visit the [Wiki](https://github.com/IlyaTsyganov/LAB-Plus/wiki) for detailed instructions, feature explanations and troubleshooting.

Found a bug or have a suggestion? Open an [issue on GitHub](https://github.com/IlyaTsyganov/LAB-Plus/issues).

## Development

Start with [BUILD.md](BUILD.md) for an isolated preview, prerequisites and checks.
[AGENTS.md](AGENTS.md) gives coding rules and practical examples for contributors
and AI agents, based on the refactored code.
[ARCHITECTURE.md](ARCHITECTURE.md) maps components and ownership;
[CONTRIBUTING.md](CONTRIBUTING.md) explains how to make and review a change.
The [refactoring plan](docs/refactoring-plan.md) tracks the current branch stack
and acceptance work. [Performance reports](docs/performance.md) state their
workloads and measurement limits.

The maintained experimental version is `codex/refactored-experimental`. It
contains the complete PR #2–9 stack and the development guidance. Integration
into `main` and release publication remain separate maintainer decisions.

The [user feedback acceptance record](docs/user-feedback-acceptance.md) describes
executable installation profiles, the optional Windows 11 dossier workaround,
AI-freeze investigation and vector Entity Links with current-level source text.
It distinguishes automated checks from subsequent gameplay acceptance.
The separate [Encounter Inspector](docs/encounter-inspector.md) adds authored
encounter scripts, guarded retail 1.1 command/actor observations and faster LAB
and Debug HUD updates, with explicit partial-data and gameplay-test boundaries.
Its Scenario + blockers view links verified observed commands to original source
lines and offers an independent selected-trigger world outline. Commands created
before observation remain unmapped; trigger outlines currently show world bounds.

Every pull request, including a draft or a PR into a refactoring branch, runs
**Pull request checks / Windows build and fixtures**. It builds the native code,
runs architecture and behavioral fixtures and validates the runtime package.
Its token has read-only access. Browser/GPU and real-game acceptance are separate
checks; a PR check does not publish a release.

## Purpose & Disclaimer

LAB Plus is developed exclusively for educational, research and practice purposes, with a particular focus on understanding DOOM Eternal's game mechanics and improving speedrunning knowledge and techniques.

The software is not intended to provide an unfair advantage over other players, facilitate cheating in competitive environments or interfere with the experience of other users.

LAB Plus is an independent, unofficial community project. The author does not claim ownership of DOOM Eternal or any associated trademarks, copyrights, game assets or other intellectual property. All respective rights remain with their original owners. No infringement of third-party rights is intended.

LAB Plus is not affiliated with, sponsored by or endorsed by id Software, Bethesda Softworks or their respective parent companies.

**Use at your own risk.** The software is provided "as is", without warranties of any kind. The author assumes no responsibility for crashes, data loss, game instability, account restrictions or other consequences arising from its use, to the extent permitted by applicable law.

Users are responsible for complying with applicable game and platform terms of service, as well as the rules of any speedrunning communities or events in which they participate.

---

Licensed under [GNU GPL v3](LICENSE).

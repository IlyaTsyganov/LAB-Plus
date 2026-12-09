---
name: labplus-console-cvars
description: Add or review LAB Plus native console cvars and action commands, including no-argument help, engine toggle behavior, registration and compatibility checks.
---

# LAB Plus console contracts

Read [the console contract](../../../docs/console-toggle-binds.md) when changing
console registration or behavior. Use the existing native cvar/command owners;
the general project rules remain in [AGENTS.md](../../../AGENTS.md).

- A setting-like binary control must be a genuine native BOOL cvar so standard
  `toggle <name>` and `bind x "toggle <name>"` work. An action accepting `0/1`
  alone is not toggleable. Do not register an action and cvar with the same name.
- Calling a cvar without arguments must show its current value, factory default
  and a useful description. Explain the effect of `0/1` and relevant limits.
  Keep the factory default separate from loaded preferences. Late-created retail
  cvars lose description/completion metadata: restore it only after confirming
  that the inline storage belongs to LAB, using `completeOwnedLabCvarMetadata`.
- Binary value completion offers `0` and `1`. `toggle` is a separate engine
  command, never a suggested postfix value. Reuse existing numeric ranges and
  completion metadata for nonbinary controls.
- Parameterized actions called without required arguments print their own
  description and syntax without taking the action. Preserve intentional
  zero-argument actions and explicitly documented read-only queries.
- Choose persistence deliberately. Saved settings use the existing catalogue
  and transport; temporary game operations stay outside preferences, INI and
  the native archive flag. A transient control reports requested state separately
  from observed success, waiting and failure; describe its status command.
- Keep native registration, binding reads and setters on their owning game
  callback. Queue intent from other callbacks. Preserve verified per-image ABI,
  exact-name/data ownership checks and foreign-object refusal. Label a command
  fallback honestly when native registration is unavailable.

Add regression checks for bare-query description/current/default, type/range
and completion, action help without execution, native/fallback name uniqueness,
and the affected toggle/persistence/lifetime behavior. Include changed native
suites in both build scripts and rebuild them. Report synthetic bridge tests,
read-only EXE audits and real in-game `toggle`/bind acceptance separately; a mock
setter round trip does not execute the engine's `toggle` command.

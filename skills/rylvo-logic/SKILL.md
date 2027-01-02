---
name: rylvo-logic
description: Write game rules in Rylvo scenes - levels (restart, goto), saved games, variables (score, lives, flags), expressions, condition triggers (when), repeating timers (every), guards (if), and the set, if/then/else, after/do and log actions; show variables and expressions in the HUD; test with the eval op. Use for win/lose conditions, counters, timers, cooldowns, random events and any game logic.
---

# Game logic in Rylvo

## Variables and state
- Declare variables first: `"vars": {"coins": 0, "lives": 3, "won": false, "name": "Ann"}` (numbers, text, true/false). `set` cannot create new ones: a typo is a load error with the path.
- Per-entity state lives in `meta`: read `hero.meta.hp`, write with `set` (`"hero.meta.hp": "hero.meta.hp - 10"`).

## Expressions (strings)
`coins + 1`, `hero.position.y < 0`, `distance(hero, goal) < 2`, `count(coin) == 0`, `pressed(use)`, `won ? 'Win' : ''`, `random(1, 6)`. Operators `+ - * / % == != < <= > >= && || ! ?:`; functions min max abs floor ceil round sqrt pow sign clamp random distance count exists has pressed held saved str num len value. Names: variables, `tick`, `time` (seconds), `id.position.x`, `id.velocity.y`, `id.speed`, `id.scale`, `id.kind`, `id.meta.key`. Missing entity or meta key = null. Quote odd ids: `exists('coin-1')`. Check with `{"op": "eval", "expr": "..."}`. Full reference: docs/logic.md.

## Triggers
- `{"when": "coins >= 3", "once": true, "actions": [...]}`: fires when it becomes true (`on`: enter default, exit, inside = every tick while true).
- `{"every": 1, "actions": [...]}`: every second (rounded to ticks).
- `"if": "!won"` on any trigger (zones and presses too) is a guard.
- Zones and presses as in rylvo-behaviors / rylvo-controls. `$entity`, `$trigger`, `$n` are replaced in strings and keys.

## Actions
- `{"set": {"coins": "coins + 1", "$entity.meta.hit": true}}` - all values computed first; a string is an expression (text literal: `"'hi'"`); null removes a meta key.
- `{"if": "coins >= 3", "then": [...], "else": [...]}`
- `{"after": 2, "do": [...]}` - timers are saved with the scene (`timers`), so undo and checkpoints keep them.
- `{"log": "score {coins * 10}"}` - in the event's `log`, printed by `rylvo play`, logcat on Android.

## Levels and saved games
- `{"goto": {"scene": "level2.json", "keep": ["score"]}}` (same folder), `{"restart": {"keep": ["best"]}}` or `{"restart": true}`: at the end of the tick; one change per tick.
- `{"save_game": "slot1"}`, `{"load_game": "slot1"}`, `{"delete_save": "slot1"}`; `saved(slot1)` in expressions (a "Continue" button: `"visible": "{saved(slot1)}"`).
- serve writes saves to `saves/` beside the scene (`--saves DIR` to change); read the JSON there to check.
- `files` / `rylvo build` include every level reachable by goto.

## HUD
`"text": "Coins {coins} · {coins * 10} pts"`, `"visible": "{won}"`: tokens are variables, fields, then expressions; `{x|fallback}`.

## Workflow
1. Declare `vars`. 2. Add triggers. 3. `eval` the conditions. 4. `checkpoint`, then `step` or `input`, and read `triggers` (events with `log` and `errors`). 5. `restore` and adjust.

## Pitfalls
- `$entity` alone is an id, not text: write `'$entity'` to compare or store it.
- A `when` true at the start fires on tick 1; use `once` for one-shot wins.
- `rename` does not rewrite ids inside expressions.
- Triggers run in name order after due timers; the targets of one `set` do not see each other.

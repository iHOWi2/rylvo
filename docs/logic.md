# Game logic · Rylvo 0.22

Scores, lives, timers, win and lose conditions, doors that need three keys: game rules are written in the scene as **variables**, **expressions** and **triggers** with actions. Everything is JSON, saved with the scene, undone with `undo` and deterministic (the same scene and inputs give the same game, random numbers included).

```json
{"vars": {"coins": 0, "won": false},
 "triggers": {
   "collect": {"zone": {"center": [0, 0, 0], "radius": 1.5}, "who": {"tags": ["coin"]},
               "actions": [{"set": {"coins": "coins + $entity.meta.value"}}, {"remove": "$entity"},
                           {"log": "coin! {coins} now"}]},
   "win":     {"when": "coins >= 3", "once": true,
               "actions": [{"set": {"won": true}}, {"after": 2, "do": [{"patch": {"weather": {"rain": 0}}}]}]},
   "clock":   {"every": 1, "if": "!won", "actions": [{"set": {"hero.meta.time": "hero.meta.time + 1"}}]}},
 "hud": {"elements": {"score": {"type": "text", "text": "Coins {coins} · {coins * 10} pts"},
                      "banner": {"type": "text", "text": "You win!", "visible": "{won}"}}}}
```

## Variables

`vars` declares the game's variables with their starting values: numbers, text or true/false (up to 256; names are a letter or `_` then letters, digits and `_`, not `tick`, `time`, `true`, `false` or `null`). The scene always holds their current values, so `inspect`, `save`, checkpoints and `undo` include them. Actions cannot create variables: setting an undeclared one is an error when the scene loads, which catches typos. Change them from outside with `patch` (`{"vars": {"coins": 5}}`).

Entity `meta` is the other place for state (per-entity health, a door's key count): expressions read it and `set` writes it.

## Expressions

Expressions are strings. They are checked when the scene loads (syntax and variable names, with the field path in the error) and compiled once.

| | |
|---|---|
| Values | `12`, `1.5`, `1e3`, `'text'` or `"text"`, `true`, `false`, `null` |
| Names | variables; `tick`; `time` (seconds, `tick / 60`) |
| Entity fields | `id.position.x` (`.y`, `.z`; `id.position` is a list), `id.velocity.y`, `id.speed`, `id.scale`, `id.kind`, `id.tags`, `id.meta.key.sub` |
| Operators | `+ - * / %` · `== != < <= > >=` · `&& \|\| !` · `cond ? a : b` · parentheses |
| Maths | `min(a, b, ...)`, `max`, `abs`, `floor`, `ceil`, `round(x)`, `round(x, digits)`, `sqrt`, `pow(a, b)`, `sign`, `clamp(x, lo, hi)` |
| Random | `random()` 0 to 1 · `random(n)` whole number 0 to n-1 · `random(a, b)` whole number a to b |
| World | `distance(a, b)` metres between two entities · `count(tag)` entities with a tag · `exists(id)` · `has(id, tag)` |
| Controls | `pressed(action)` pressed this tick · `held(action)` value -1 to 1 |
| Saved games | `saved(slot)` whether a saved game exists in that slot |
| Text | `str(x)`, `num('42')`, `len(x)` (characters) · `value('path')` looks up a name or an entity field given as text |

Rules worth knowing:
- `+` joins text when either side is text (`'Coins: ' + coins`); other arithmetic needs numbers (true and false count as 1 and 0). `%` has the sign of the divisor (`-7 % 3` is 2). Dividing by zero is an error.
- `&&` and `||` stop early and give true or false. False, 0, null, empty text and empty lists are false.
- `==` compares values (`2 == 2.0`); `<` and friends compare text alphabetically when both sides are text.
- A field of a missing entity, or a missing meta key, is `null` (a collected coin does not break a rule); an unknown field such as `hero.wings` is an error.
- In `distance`, `count`, `exists`, `has`, `pressed`, `held`, `saved` and `value` a bare name is taken as text: `distance(hero, coin)` is `distance('hero', 'coin')`. Quote ids with spaces or dashes: `exists('coin-1')`, `value('my coin.meta.value')`.
- `random` is deterministic: it depends on the scene `seed`, the tick and how many numbers were drawn in that tick.
- In trigger strings `$entity`, `$trigger` and `$n` are replaced first, in keys too: `$entity.meta.hp` is the firing entity's health, `'$entity'` (quoted) its id as text.

Try any expression against the current scene with the `eval` op: `{"op": "eval", "expr": "distance(hero, coin) < 2"}` → `{"value": true}`.

## Triggers

Besides zones (see [behaviors.md](behaviors.md)) and control presses (`action`), a trigger can be:

- **`when`**: an expression checked every tick. With `on: "enter"` (the default) it fires when the expression becomes true, `"exit"` when it becomes false, `"inside"` on every tick while it holds. A condition true from the start fires on the first tick. If it cannot be worked out (say `null > 1`) it counts as false, and the error is reported once in the events (`"event": "error"`) until it changes or recovers.
- **`every`**: seconds; fires on every multiple of that time from tick 0, rounded to whole ticks (at least one).

`when` and `every` triggers have no zone, `who` or `action`; `$entity` is the controls' player (empty without one). Any trigger can add **`if`**, a guard expression: a firing only happens while it holds (`$entity` and `$n` are those of the firing). `once` and `cooldown` work as for zones. Triggers run in name order, after the timers of the tick.

## Actions

On top of the actions in [behaviors.md](behaviors.md):

| Action | Does |
|---|---|
| `{"set": {"coins": "coins + 1", "hero.meta.hp": "hero.meta.hp - 10", "won": true}}` | Sets variables and meta keys. A string is an expression; a number or true/false is itself; `null` removes a meta key. Every value is worked out and every target found before anything changes, so targets do not see each other and a failing one changes nothing. Literal text is an expression too: `"'hello'"`. |
| `{"if": "coins >= 3", "then": [...], "else": [...]}` | Runs one list or the other (either may be left out). |
| `{"after": 2, "do": [...]}` | Runs the list later: seconds, or an expression giving them (`"after": "1 + random(3)"`), rounded to ticks. Waiting timers are saved in the scene (`timers`), so saves, checkpoints and undo keep them; at most 256 wait at once. |
| `{"log": "coins: {coins}"}` | A message; `{...}` parts are filled in like HUD text. It comes back in the event's `log`, `rylvo play` prints it, and Android writes it to logcat (`adb logcat -s rylvo`). |

`if` and `after` nest up to 8 deep; each list holds up to 32 actions. A failed action is reported in the event's `errors` (`"set: division by zero"`) and the next one still runs.

Events from `step`, `input` and `record` look like `{"trigger": "win", "event": "when", "entity": "hero", "tick": 90, "log": ["..."]}`; event is `enter`, `exit`, `inside`, `press`, `when`, `every`, `timer` or `error`.

## Levels and saved games

| Action | Does |
|---|---|
| `{"restart": true}` or `{"restart": {"keep": ["best"]}}` | Starts the scene again from its file. |
| `{"goto": {"scene": "level2.json", "keep": ["score", "lives"]}}` | Goes to another scene file in the same folder (levels of a game share a folder). |
| `{"save_game": "slot1"}` | Saves the whole game as it is now (variables, entities, timers, trigger states) in a slot. |
| `{"load_game": "slot1"}` or `{"load_game": {"slot": "slot1", "keep": ["coins"]}}` | Continues from a saved game. |
| `{"delete_save": "slot1"}` | Deletes a saved game. |

`restart`, `goto` and `load_game` happen at the end of the tick: the rest of the action list still runs in the old scene, the old scene's other triggers and timers do not fire that tick, and at most one change happens per tick. `keep` carries variables into the new scene when it declares them too (say a score, or a best time). The event is `{"event": "scene", "kind": "goto", "scene": "level2.json", "trigger": ...}`. In `serve` a level change is part of the `step` and is undone with it.

Slot names are 1 to 32 letters, digits, `_` or `-`. Saved games live where the runtime keeps them: in `rylvo play` and built desktop games, the user's data folder (`~/.local/share/rylvo/GAME/saves` or `%APPDATA%/Rylvo/GAME/saves`, GAME being `game.id` or the scene name); on Android, the app's private storage, which survives app updates; in `serve` and other commands, a `saves` folder beside the scene. `--saves DIR` chooses another folder. A saved game is a JSON file (`{"format": "rylvo-save", "version": 1, "scene": ..., "state": {...}}`), written whole or not at all.

`rylvo build` and the `files` op follow `goto` actions: every level a game can reach ships with what it uses.

## HUD

HUD templates (`text`, `label`, `value`, `visible`) look a token up as a variable first, then as a field (`{tick}`, `{time}` as m:ss, `{hero.meta.hp}`), then as an expression: `{coins}`, `{coins * 10}`, `{won ? 'Victory' : ''}`, `{max(0, 60 - time)}`. A token that fails or gives null shows its fallback (`{hero.meta.key|none}`).

## Limits and notes

- `rename` updates literal ids in actions, nested ones included, but not ids written inside expressions (`exists(lamp)`, `lamp.meta.on`): rename those by hand, or use `$entity`.
- Expressions are at most 2048 bytes; text values at most 4096 bytes; meta at most 16 KiB per entity.
- Logic runs on the simulation tick (60 per second), the same in `step`, `record`, `rylvo play` and built games.

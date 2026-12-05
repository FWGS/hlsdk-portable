# Advanced map scripting and entity logic

This integration ports selected mapper-facing systems from **Half-Life Featureful SDK** into the maintained server DLL. The goal is to give map authors reusable value references, vector/scalar calculations, and conditional/iterative entity logic without replacing the existing Half-Life entity system.

## Locus references

Featureful's Locus model associates each entity with three values:

- **Position (`[LP]`)** — normally the entity origin; calculator entities can report other positions.
- **Velocity (`[LV]`)** — normally the entity velocity or a calculated direction.
- **Ratio (`[LR]`)** — a scalar; `CBaseMonster` now reports the remaining health fraction.
- **Entity (`[LE]`)** — a direct reference to a named entity.

Map values accept literal vectors/scalars or entity targetnames. Special references include `!activator`, `*locus` (an alias for `!activator`), and `*player`. For `*player`, this port uses the activator when it is a player; otherwise it resolves the first connected player. That default is intended for the project's single-player maps.

## Calculation entities

| Entity | Purpose |
|---|---|
| `calc_position` | Gets an entity origin, eyes, top, center, bottom, attachment, random point, chained calculated position, or body target; optionally adds an offset |
| `calc_ratio` | Transforms a ratio with inversion, sign, reciprocal, powers, trigonometry, offset, scale, bounds and cast modes |
| `calc_numfromvec` | Converts a vector component, length, pitch or yaw into a ratio |
| `calc_vecfromnums` | Builds a vector from scalar components and an optional base vector |
| `calc_subvelocity` | Gets velocity from movement, angles, player view angles, attachments, or another calculator |
| `calc_velocity_path` | Creates a direction/velocity toward a target point or vector offset |
| `calc_velocity_polar` | Rotates, normalizes and scales a source velocity, with optional offset |
| `calc_eval_number` | Evaluates two or three scalar operands and can report the result as a ratio or selected vector component |
| `locus_variable` | Captures Position, Velocity and Ratio values into a temporary named entity and optionally fires a target |
| `locus_beam` | Creates a beam between entity references, positions and/or direction references |

These values are evaluated on demand, allowing effects and logic to follow moving entities. Avoid recursive calculator chains: a calculator must not indirectly request its own result.

## Logic entities

`trigger_compare` compares two literal or Locus-derived numbers. It supports equal, not-equal, greater/less and inclusive comparisons, with independent outputs for comparison pass/fail, equality, inequality, less-than, greater-than, and calculation failure. It can also be used as a master.

`trigger_entity_iterator` iterates entities filtered by targetname and/or classname. It can filter living/dead entities, apply Off/On/Toggle to each matched entity's targets, fire a completion target, and remove itself after a configured number of runs.

## Build and editor setup

The new server sources are registered in `dlls/CMakeLists.txt`; the Waf build already discovers `dlls/*.cpp` automatically. For mapping, use **`mapping/halflife_featureful.fgd`** as the single Half-Life game FGD in Hammer or Jackhammer. It is a self-contained file: the standard Half-Life 3.0.0.1 definitions are combined with the project's `env_fog` and all 12 advanced map-logic entities. Do not load `mapping/env_fog.fgd` or `mapping/featureful_advanced_map_logic.fgd` separately when using the combined file. The two fragments remain in the repository as modular reference copies.

## Integration notes

The port extends `CBaseEntity` with `CalcPosition`, `CalcVelocity` and `CalcRatio` virtual hooks, adds Featureful-compatible activator/player targetname resolution, and adds random vector literal parsing. `CBaseMonster::CalcRatio` returns a health fraction for living monsters/players and zero for dead entities. Other entity types retain the default ratio of zero unless given an override.

## Attribution

Ported/adapted from **FreeSlave's Half-Life Featureful SDK**. Featureful's Locus documentation credits Spirit of Half-Life for the underlying concept. See [`THIRD_PARTY_NOTICES.md`](../THIRD_PARTY_NOTICES.md) for exact source references and license information.

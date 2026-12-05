# Third-party notices and attribution

## Half-Life Featureful SDK — FreeSlave

Repository: https://github.com/FreeSlave/halflife-featureful
Reference branch inspected: `featureful` (December 5, 2026)

This SDK integration ports/adapts the following material from Half-Life Featureful SDK:

- `dlls/locus.cpp` and `dlls/locus.h`: Locus value resolution, `calc_*` entities, `locus_variable`, and `locus_beam`.
- `dlls/map_logic.cpp`: `trigger_compare` and `trigger_entity_iterator`, extracted from Featureful's `dlls/triggers.cpp` and placed in a separate source file in this SDK.
- `mapping/featureful_advanced_map_logic.fgd`: mapper-facing entity definitions copied/adapted from Featureful's `fgd/halflife.fgd`.

Credit: **FreeSlave**, author of the Half-Life Featureful SDK. Featureful's own Locus documentation attributes the underlying Locus concept to **Spirit of Half-Life**. The original entity descriptions in the FGD fragment are retained from Featureful and should remain attributed if the definitions are redistributed.

This is a direct source port/adaptation, not a clean-room reimplementation. The repository's existing `LICENSE` file remains present and unmodified. Featureful's root license is the Half-Life 1 SDK license and includes the free-of-charge distribution restriction and requirement to include the Valve license. Preserve all original copyright and license notices in redistributed source.

Upstream source references:
- Locus documentation: https://github.com/FreeSlave/halflife-featureful/blob/featureful/documentation/content/docs/entity-guide/locus-system.md
- Locus implementation: https://github.com/FreeSlave/halflife-featureful/blob/featureful/dlls/locus.cpp
- Logic entity implementations: https://github.com/FreeSlave/halflife-featureful/blob/featureful/dlls/triggers.cpp
- Mapper definitions: https://github.com/FreeSlave/halflife-featureful/blob/featureful/fgd/halflife.fgd
- Upstream license: https://github.com/FreeSlave/halflife-featureful/blob/featureful/LICENSE
## Half-Life base FGD

`mapping/halflife_featureful.fgd` includes the standard Half-Life 3.0.0.1 game definitions from `halflife.fgd`, mirrored at https://github.com/valvhammer/hl-fgds. The original base-file header and version comments are retained in the combined file.

The combined FGD also includes this project's `env_fog` definition and the Featureful advanced map-logic definitions described above. Use the combined file as one editor FGD; do not load the component fragments alongside it.

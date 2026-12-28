# SmartEffects

Keep your own effects bright while toning down selected hits, buffs and level-up effects on nearby players. SmartEffects uses the player the effect is **attached to**. If another player casts Blessing on you, the effect on your character uses **My character**.

## Try it

1. Open **Graphics > SmartEffects** in the plugin manager and enable the plugin.
2. Lower **Other players** to **25%** and keep **My character** at **100%**. The village preview repeats Blessing on your character and a bystander.
3. For a crowded party, try **Party members** at **70%** and **Guild members** at **50%**. Party membership takes priority over guild membership. Guild detection uses the roster available to the client.

The four player sliders range from **10% to 100%**. Each enabled effect type has a second slider from **0% to 100%**. All sliders start at 100%. With the default settings the plugin installs no hooks.

## Combining settings

- **Unchecked type** leaves that visual unchanged for everyone, even with adaptive opacity or distance fading.
- **100% for a type** uses the full player setting. At **50%** for hits and **40%** for other players, hits on those players use **20%**. Type sliders also apply to your character.
- **0% for a type** skips supported visuals of that type for all player groups. It does not mute sounds, remove status effects or hide the character. Positive settings keep at least 1% opacity after rounding.

| Option | What changes |
| --- | --- |
| Fade distant effects | Starts at 5 map cells by default. Change the start from 1 to 30 cells. Opacity falls linearly over the next 10 cells, then stays at a quarter of the group value. Distance uses the ground plane. |
| Adaptive opacity | Reduces other players’ group opacity below the target FPS. At a sustained 30 FPS with a 60 FPS target, 50% becomes 25%. Adaptive alone never goes below 10%. |
| Smooth adaptive opacity | Enabled by default when Adaptive is on. Filters FPS once per rendered frame to soften sudden changes. Turn it off for immediate changes. |
| Soften additive flashes | Reduces RGB intensity by another 25% on supported glowing animation layers when their final opacity is below 100%. |

Distance and adaptive opacity leave your character alone. The plugin applies adaptive opacity first, distance second and the effect slider last. At 40% for other players and 50% for hits, a distant hit beyond the fade range uses 5% with adaptive opacity off. Dimming alone does not guarantee a higher frame rate.

## Effect types

Each switch controls which effects use the four player sliders and adaptive opacity. Flash softening applies only to supported additive animation layers. Turn a type off to leave it untouched for everyone. For example, to dim attacks on strangers but keep their healing visible, set **Other players** to **25%**, leave **Dim hits and attacks** on and turn **Dim healing and SP recovery** off.

| Type | Examples | Default | Village preview |
| --- | --- | --- | --- |
| Hits and attacks | Bash, elemental hits | On | Holy Cross |
| Healing and SP recovery | Colored heals, HP and SP recovery orbs | On | Heal |
| Buffs and shields | Kyrie, Gloria, Endure | On | Blessing |
| Level-up effects | Base and job levels | On | Base level up |
| Skill auras | Steel Body, Soul Light, Telekinesis Intense, Offertorium ring | Off | Lord Knight Concentration |
| Crafting and refining | Potions, runes, mixtures, success and failure animations | Off | Successful refinement |
| Debuffs | Dark Crow, Chill, Oratio, Venom Impress, Frost Misty | Off | Lex Divina |
| Red and blue body glows | Red and blue light overlays | Off | Blue glow |
| Afterimages | Blur trails and ninja afterimages | Off | Ninja afterimages |
| Equipment | Weapon effect layer and supported headgear animations | Off | Knight swinging a sword |

Select a type in the village preview to compare its example on both characters. Equipment uses the village knight. Lower **Other players** first so that toggling the type has a visible effect. With all types off, the plugin installs no hooks.

## Coverage

[Policy.h](Policy.h) lists the regular effect IDs. [Plugin.cpp](Plugin.cpp) handles body glows, afterimages and equipment. Monster effects, forced effects and effects without an identifiable player pass through. Unknown IDs pass through unless the client explicitly marks them as supported equipment visuals. The plugin respects the client's visibility checks. It cannot bring back effects hidden by the game or another plugin.

Animation layers with a supported blend mode, the primitives launched by a listed effect and the heals the client creates through its separate effect manager are adjusted. The plugin restores colors after each draw.

**Red and blue body glows** scales only the extra color layer for `EF_REDLIGHTBODY` and `EF_BLUELIGHTBODY`. The red layer stays unchanged while Earth Shaker is active. **Afterimages** adjusts the fading copies created by `EF_MAKEBLUR`, `EF_BUNSINJYUTSU` and `EF_BUNSINJYUTSU2` while the source effect is active. The original sprite, its tint, stealth, hallucinations and decoys are left alone. Both switches start off. To see the trail clearly in play, move while the effect is active.

**Equipment** adjusts the separate weapon effect layer and headgear animations identified by the client. The weapon, shield, hat sprites and ordinary skill effects keep their own rendering. Head attachment alone does not identify a cosmetic STR particle, so the particle must also carry a hat effect ID. Some cosmetic effects share skill IDs or use other renderers and remain unchanged.

## Build and verify

From the repository root with the [project toolchain](../../../README.md) configured, run

```sh
python scripts/build.py --plugin SmartEffects,PreviewScene
```

Use the matching executable, host and plugins from the same build. PreviewScene is only needed for the manager preview. Do not mix DLLs from different client builds.

To check the result, compare the two Blessing effects in the preview, then check a party member who is also in your guild. To restore normal rendering, reset the player and type sliders to 100% and turn off adaptive opacity and distance fading.

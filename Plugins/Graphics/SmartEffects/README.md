# SmartEffects

Keep your own effects bright while toning down selected hits, buffs and level-up effects on nearby players. SmartEffects uses the player the effect is **attached to**. If another player casts Blessing on you, the effect on your character uses **My character**.

## Try it

1. Open **Graphics > SmartEffects** in the plugin manager and enable the plugin.
2. In **Players**, choose **Custom**. Lower **Other players** to **25%** and keep **My character** at **100%**. The village preview repeats Blessing on your character and a bystander.
3. For a crowded party, try **Party members** at **70%** and **Guild members** at **50%**. Party membership takes priority over guild membership. Guild detection uses the roster available to the client.

The four player sliders range from **10% to 100%**. Type sliders range from **0% to 100%**, except ground flashes, which have a **35%** minimum. Ground flashes start at 65% with dimming off. Other opacity sliders start at 100%. With the default settings the plugin installs no hooks.

## Settings sections

Choose a section at the top of SmartEffects. Switching sections leaves your other settings active. You can set a slider in advance. It takes effect when you enable the corresponding option. Player sliders apply only to **Custom**.

| Section | Controls |
| --- | --- |
| Players | Preset and custom opacity by player group |
| Combat | Hits, ground flashes, debuffs and additive flash softening |
| Support | Healing, SP recovery, buffs, shields and skill auras |
| Progression | Level-up effects, persistent level auras, crafting and refining |
| Appearance | Body glows, afterimages, equipment effects and footprints |
| Automatic | Adaptive opacity, distance fading and crowd mode |
| Catalog | Search, per-effect percentages and full-brightness exceptions |

## Effect catalog

Open **Catalog** and search by name, client symbol or exact ID. Select a type to narrow the 104 entries, or use **Only changed** for overrides and exceptions. The catalog includes 101 character effects and three ground spell flashes. Weapon layers without an ID still use the equipment setting.

1. Enable the corresponding type, such as **Dim buffs and shields** in **Support**.
2. Select **Blessing** (42) and move the slider to 75%. This replaces the buff percentage for Blessing alone. At 40% player opacity the result is 30% before other adjustments.
3. Choose **Use type** to inherit the category again. **Keep at 100%** overrides both percentages. Unchecking it restores the saved rule.
4. In a running village preview, use **Preview** for supported examples. The manager maps 11 IDs to existing scene actions. Other entries have no dedicated preview.

Disabled types ignore their overrides. Ground flashes retain a 35% minimum. If multiple effects share an afterimage, the brightest eligible source wins. An active protected source keeps the entire trail at full brightness.

Older managers can edit the `EffectOpacity` string list directly, for example `value = ["42=75", "312=80", "75=20"]`. Use decimal IDs and whole percentages from 0 to 100. Invalid entries are ignored and the last valid value for an ID wins. Existing `KeepEffects` IDs are preserved and remain editable under **Edit IDs manually**.

## Preview Adaptive at different frame rates

In **Automatic**, enable **Adaptive opacity** and select **Simulated FPS**. Drag the slider from 1 to 240 FPS or pick 15, 30, 45, 60 or 120. With a target of 60 FPS, samples of 30, 45 and 60 FPS scale other players’ group opacity to 50%, 75% and 100% respectively, subject to the 10% group minimum. Your own character is unaffected by Adaptive.

Only the preview's Adaptive input changes. The simulator does not throttle rendering or save a game setting. Select **Real FPS** to use measured FPS again. Live simulation requires SmartEffects 1.8 and PreviewScene 0.26 or later. Without a live scene, expand **Estimated Blessing opacity (ID 42)** to compare the calculated values.

## Presets

**Custom** is the default. Switching presets keeps your custom sliders and applies only the four group levels below. The type sliders, exceptions and automatic adjustments stay as configured.

| Preset | My character | Party | Guild | Others |
| --- | ---: | ---: | ---: | ---: |
| Custom | Your slider | Your slider | Your slider | Your slider |
| Normal | 100% | 90% | 80% | 70% |
| WoE | 100% | 65% | 40% | 15% |
| MVP | 100% | 85% | 60% | 30% |
| Minimal | 100% | 30% | 20% | 10% |

**Always keep at full brightness** accepts numeric effect IDs from the client. Add `42` to preserve Blessing or `312` to preserve Heal, even if a type slider is set to zero. This also bypasses flash softening. Effects with different IDs need separate entries. Weapon sprite layers have no effect ID. When several blur effects share the same trail, protecting any active source preserves the trail. The game still decides which effects are visible.

## Crowd mode

Enable **Crowd mode** to dim other players as the area fills up. The radius defaults to 15 map cells and ranges from 1 to 30. The client counts other visible, enabled player characters, excluding hidden, cloaked and invisible actors. The count updates at most four times a second during continuous play. Opacity moves smoothly toward the new multiplier.

| Nearby players | 0–5 | 6–15 | 16–30 | 31–50 | 51+ |
| --- | ---: | ---: | ---: | ---: | ---: |
| Multiplier | 100% | 75% | 50% | 25% | 10% |

At 20 nearby players, a party setting of 60% becomes 30% before the type slider. Your own character stays at the chosen level. Selecting the crowd setting in the village preview adds extra residents.

## Ground spell flashes

**Dim ground spell flashes** is off by default. It affects additive animation layers of player casts of Storm Gust (89), Lord of Vermilion (90) and Meteor Storm (92). These use the caster’s group and distance. The slider starts at 65% and the final intensity has a 35% floor. Ordinary layers, separate area markers, sounds and camera motion stay unchanged. Flash softening does not apply to these layers.

The plugin matches a regular ground cast to its temporary launcher and checks that the same caster is still present. Unmatched launches, monster casts, alternate reduced-effect paths and casts already in progress when the plugin loads pass through. The village preview uses Storm Gust.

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

Distance and adaptive opacity leave your character alone. The plugin applies adaptive opacity, distance, the crowd multiplier and finally the type slider. At 40% for other players and 50% for hits, a distant hit beyond the fade range uses 5% with adaptive opacity off. Dimming alone does not guarantee a higher frame rate.

## Effect types

Each switch controls which effects use the four player sliders and adaptive opacity. Flash softening applies only to supported additive animation layers. Turn a type off to leave it untouched for everyone. For example, to dim attacks on strangers but keep their healing visible, set **Other players** to **25%**, leave **Dim hits and attacks** on and turn **Dim healing and SP recovery** off.

| Type | Examples | Default | Village preview |
| --- | --- | --- | --- |
| Hits and attacks | Bash, cold and other elemental hits | On | Holy Cross |
| Healing and SP recovery | Colored heals, HP and SP recovery orbs | On | Heal |
| Buffs and shields | Kyrie, Gloria, Endure | On | Blessing |
| Level-up effects | Base and job levels | On | Base level up |
| Persistent level auras | Rings, sparkles and orbs | Off | Level 99 aura |
| Skill auras | Steel Body, Moon rings, Soul Light, Telekinesis Intense, Offertorium ring | Off | Lord Knight Concentration |
| Crafting and refining | Potions, runes, mixtures, success and failure animations | Off | Successful refinement |
| Debuffs | Dark Crow, Chill, Oratio, Venom Impress, Frost Misty | Off | Lex Divina |
| Red and blue body glows | Red and blue light overlays | Off | Blue glow |
| Afterimages | Blur trails and ninja afterimages | Off | Ninja afterimages |
| Equipment | Weapon effect layer and supported headgear animations | Off | Knight swinging a sword |
| Decorative footprints | Static and animated costume trails | Off | Requires a footprint costume |

Hits use the opacity of the player they appear on, not the attacker's. Hits on monsters stay at full brightness, whoever attacks.

Select a type in the village preview to compare its example on both characters. Equipment uses the village knight. Lower **Other players** first so that toggling the type has a visible effect. With all types and ground flashes off, the plugin installs no hooks.

## Coverage

[Policy.h](Policy.h) lists the regular effect IDs. [Plugin.cpp](Plugin.cpp) handles body glows, afterimages and equipment. Monster effects, forced effects and effects without an identifiable player pass through. Unknown IDs pass through unless the client explicitly marks them as supported equipment visuals. The plugin respects the client's visibility checks. It cannot bring back effects hidden by the game or another plugin.

Animation layers with a supported blend mode, the primitives launched by a listed effect and the heals the client creates through its separate effect manager are adjusted. The plugin restores colors after each draw.

**Red and blue body glows** scales only the extra color layer for `EF_REDLIGHTBODY` and `EF_BLUELIGHTBODY`. The red layer stays unchanged while Earth Shaker is active. **Afterimages** adjusts the fading copies created by `EF_MAKEBLUR`, `EF_BUNSINJYUTSU` and `EF_BUNSINJYUTSU2` while the source effect is active. The original sprite, its tint, stealth, hallucinations and decoys are left alone. Both switches start off. To see the trail clearly in play, move while the effect is active.

**Equipment** adjusts the separate weapon effect layer and headgear animations identified by the client. The weapon, shield, hat sprites and ordinary skill effects keep their own rendering. Head attachment alone does not identify a cosmetic STR particle, so the particle must also carry a hat effect ID. Some cosmetic effects share skill IDs or use other renderers and remain unchanged.

**Persistent level auras** controls the native ring, sparkle and orb effects for levels 99, 150, 160, 185 and fourth jobs. The regular level-up animation still uses **Dim level-up effects**. To keep a whole aura at full brightness, add all its IDs to the exception list.

| Aura | Effect IDs |
| --- | --- |
| 99 | 200, 976, 977 |
| 150 | 978, 979 |
| 160 | 1022, 1023 |
| 185 | 1226, 1227 |
| Fourth job | 2275, 2276 |

Custom costume auras rendered by the separate Auras plugin (1325–1346) are outside this setting.

**Decorative footprints** affects PNG tracks (2411) and both the ground and upper layers of supported STR tracks (2412). The game selects these assets from the equipped costume. The preview does not equip a costume. Test with a character wearing a footprint item, walk several cells and compare 100%, 25% and 0%. The in-game option to hide other players’ footprints still takes precedence.

## Build and verify

From the repository root with the [project toolchain](../../../README.md) configured, run

```sh
python scripts/build.py --plugin SmartEffects,PreviewScene
```

Use the matching executable, host and plugins from the same build. PreviewScene is only needed for the manager preview. Do not mix DLLs from different client builds.

To check the result, compare the two Blessing effects in the preview, then check a party member who is also in your guild. Use **Reset all** to restore the plugin defaults, including empty override and exception lists.

# SmartEffects

Keep your own effects bright while toning down selected hits, buffs and level-up effects on nearby players. SmartEffects uses the player the effect is **attached to**. If another player casts Blessing on you, the effect on your character uses **My character**.

## Try it

1. Open **Graphics > SmartEffects** in the plugin manager and enable the plugin.
2. Lower **Other players** to **25%** and keep **My character** at **100%**. The village preview repeats Blessing on your character and a bystander.
3. For a crowded party, try **Party members** at **70%** and **Guild members** at **50%**. Party membership takes priority over guild membership. Guild detection uses the roster available to the client.

All four sliders start at **100%** and go down to **10%**. Both switches start off. With these defaults the plugin installs no hooks.

| Option | What changes |
| --- | --- |
| Soften additive flashes | Reduces RGB intensity by another 25% on additive animation layers. Only affects groups dimmed below 100%, by their slider or by adaptive opacity. It does not filter the whole screen. |
| Adaptive opacity | Dims other players further below the target frame rate. Your own effects stay at the level you chose. |
| Target FPS | Available when adaptive opacity is on. The default is 60 FPS. At 30 FPS, a 50% setting becomes 25%. The result never drops below 10%. |

Adaptive opacity keeps drawing the effects. It is intended to reduce visual clutter and does not guarantee a higher frame rate.

## Coverage

[Policy.h](Policy.h) lists the supported effect IDs. Monster effects, unknown IDs, forced or visibility-flagged effects and effects without an identifiable player parent pass through. The plugin respects the client's visibility checks. It cannot bring back effects hidden by the game or another plugin.

Animation layers with a supported blend mode, the primitives launched by a listed effect and the heals the client creates through its separate effect manager are adjusted. Other effects from that manager, and glows drawn as part of the character, are not. The plugin restores colors after each draw.

## Build and verify

From the repository root with the [project toolchain](../../../README.md) configured, run

```sh
python scripts/build.py --plugin SmartEffects,PreviewScene
```

Use the matching executable, host and plugins from the same build. PreviewScene is only needed for the manager preview. Do not mix DLLs from different client builds.

To check the result, compare the two Blessing effects in the preview, then check a party member who is also in your guild. Set all four sliders back to 100% and disable adaptive opacity to restore normal rendering.

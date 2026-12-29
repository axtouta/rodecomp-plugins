# SmartEffects in the village preview

Compare the **priest on the left** with **your character in the center**. Only Other players changes within each pair. The sword example uses the knight on the right.

Captured in the RO Plugins manager with SmartEffects 1.9.0 and PreviewScene 0.27.0, including local preview changes for job level, pharmacy, afterimages and both footprint types. Self stayed at 100%, Adaptive and Soften additive flashes were off, and each category was enabled at 100% for its test. The two columns show opacity settings. Actual brightness depends on blending and animation timing.

These are unedited frames from separate replays at similar points in the animation. Click any screenshot to inspect it at full size.

### Holy Cross

Watch the vertical beam over the priest.

| Other players 100% | Other players 25% |
| --- | --- |
| [![Holy Cross, Other players 100%](Holy-Cross-100.png)](Holy-Cross-100.png) | [![Holy Cross, Other players 25%](Holy-Cross-25.png)](Holy-Cross-25.png) |

### Heal

Compare the green column around the priest.

| Other players 100% | Other players 25% |
| --- | --- |
| [![Heal, Other players 100%](Heal-100.png)](Heal-100.png) | [![Heal, Other players 25%](Heal-25.png)](Heal-25.png) |

### Blessing

Look for the winged figures on either side of the left torch.

| Other players 100% | Other players 25% |
| --- | --- |
| [![Blessing, Other players 100%](Blessing-100.png)](Blessing-100.png) | [![Blessing, Other players 25%](Blessing-25.png)](Blessing-25.png) |

### Lord Knight Concentration

The golden burst fades around the priest.

| Other players 100% | Other players 25% |
| --- | --- |
| [![Lord Knight Concentration, Other players 100%](Lord-Knight-Concentration-100.png)](Lord-Knight-Concentration-100.png) | [![Lord Knight Concentration, Other players 25%](Lord-Knight-Concentration-25.png)](Lord-Knight-Concentration-25.png) |

### Lex Divina

Compare the winged figure above the priest with the one above the player.

| Other players 100% | Other players 25% |
| --- | --- |
| [![Lex Divina, Other players 100%](Lex-Divina-100.png)](Lex-Divina-100.png) | [![Lex Divina, Other players 25%](Lex-Divina-25.png)](Lex-Divina-25.png) |

### Level 99 aura

Look at the blue ring under the priest’s feet.

| Other players 100% | Other players 25% |
| --- | --- |
| [![Level 99 aura, Other players 100%](Level-99-aura-100.png)](Level-99-aura-100.png) | [![Level 99 aura, Other players 25%](Level-99-aura-25.png)](Level-99-aura-25.png) |

### Blue body glow

Look at the violet highlights on the priest’s robe.

| Other players 100% | Other players 25% |
| --- | --- |
| [![Blue body glow, Other players 100%](Blue-body-glow-100.png)](Blue-body-glow-100.png) | [![Blue body glow, Other players 25%](Blue-body-glow-25.png)](Blue-body-glow-25.png) |

### Sword swing

Watch the arc above the knight on the right. The sword remains visible.

| Other players 100% | Other players 25% |
| --- | --- |
| [![Sword swing, Other players 100%](Sword-swing-100.png)](Sword-swing-100.png) | [![Sword swing, Other players 25%](Sword-swing-25.png)](Sword-swing-25.png) |

### Job Level Up

Compare the fireworks and text above the priest with the celebration over the player. This is effect ID 158 in the effect catalog, distinct from the base-level angel.

| Other players 100% | Other players 25% |
| --- | --- |
| [![Job Level Up, Other players 100%](Job-Level-Up-100.png)](Job-Level-Up-100.png) | [![Job Level Up, Other players 25%](Job-Level-Up-25.png)](Job-Level-Up-25.png) |

### Pharmacy Success

Watch the potion above the left torch. The central potion stays bright.

| Other players 100% | Other players 25% |
| --- | --- |
| [![Pharmacy Success, Other players 100%](Pharmacy-Success-100.png)](Pharmacy-Success-100.png) | [![Pharmacy Success, Other players 25%](Pharmacy-Success-25.png)](Pharmacy-Success-25.png) |

### Ninja afterimages

Compare the fading copy behind the moving priest. The priest stays visible.

| Other players 100% | Other players 25% |
| --- | --- |
| [![Ninja afterimages, Other players 100%](Ninja-afterimages-100.png)](Ninja-afterimages-100.png) | [![Ninja afterimages, Other players 25%](Ninja-afterimages-25.png)](Ninja-afterimages-25.png) |

### Purple Star

Watch the stars and the sparkles on the ground behind the priest. This tests the animated STR trail (2412).

| Other players 100% | Other players 25% |
| --- | --- |
| [![Purple Star, Other players 100%](Purple-Star-100.png)](Purple-Star-100.png) | [![Purple Star, Other players 25%](Purple-Star-25.png)](Purple-Star-25.png) |

### PNG footprints

Look at the small, dark prints on the paving between the left torch and the walking priest. The catalog entry is 2411. The client uses separate left and right foot textures.

| Other players 100% | Other players 25% |
| --- | --- |
| [![PNG footprints at 100%](PNG-footprints-100.png)](PNG-footprints-100.png) | [![PNG footprints at 25%](PNG-footprints-25.png)](PNG-footprints-25.png) |

## Client visibility rules

### Refine Success

The hammers over the priest look equally bright in these frames. The kRO client marked Refine Success (154) for forced rendering. SmartEffects preserves that flag.

| Other players 100% | Other players 25% |
| --- | --- |
| [![Refine Success, Other players 100%](Refine-Success-100.png)](Refine-Success-100.png) | [![Refine Success, Other players 25%](Refine-Success-25.png)](Refine-Success-25.png) |

The same client also marked the base-level angel (371) for forced rendering. The legacy Level Up example (157) references a missing LevelUP.str in this archive. The updated preview uses Job Level Up and Pharmacy Success for the two categories.

## Scope

These examples cover all 12 category switches in the offline village, with Refine Success shown separately. Both PNG and STR trails were tested. In a separate offline run, SmartEffects loaded alongside BatchedCastingCircles 1.4.8 and ParticleRenderer 1.2.1 using temporary preview dependencies. Holy Cross, the level 99 aura and both footprint types rendered with Other players set to 25%. This checks coexistence in those scenes only. Live server play was outside the test scope.

The preview logged client data warnings for CPrivateAirplaneMgr, GameSettings.lua and ChampionMonsterMgr in both runs. The scenes still reached their first frame.

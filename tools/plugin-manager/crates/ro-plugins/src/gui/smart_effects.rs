//! SmartEffects 1.6 uses the manifest's single "when" condition for navigation.
//! Apply the second (effect enabled) condition here, in both settings views.
use super::{Setting, Value, Ui, theme, setting_text};

pub(super) fn visible<'a>(name: &str, setting: &Setting, get: impl Fn(&str) -> Option<&'a Value>) -> bool {
    if !setting.is_shown(&get) { return false; }
    if name != "SmartEffects" || get("Section").is_none() { return true; }
    let enabled = |key: &str| !matches!(get(key), Some(Value::Bool(false)));
    match setting.key.as_str() {
        "Self" | "Party" | "Guild" | "Others" => get("Preset").and_then(Value::as_str).is_none_or(|v| v == "Custom"),
        "TargetFPS" | "SmoothAdaptive" => enabled("Adaptive"),
        "CrowdRadius" => enabled("CrowdMode"),
        "FadeStart" => enabled("DistanceFade"),
        key => key.strip_suffix("Percent").is_none_or(|kind| enabled(&format!("Dim{kind}"))),
    }
}

// Section navigation hides settings that still affect rendering.
pub(super) fn can_reset(name: &str, settings: &[Setting], shown: &[&Setting]) -> bool {
    if name == "SmartEffects" && settings.iter().any(|s| s.key == "Section") {
        settings.iter().any(Setting::is_changed)
    } else {
        shown.iter().any(|s| s.is_changed())
    }
}

// Fixed example, not a reading from the game. Follow Policy.h's order and
// rounding after FPS and crowd smoothing have settled. No additive layers.
fn estimate<'a>(get: impl Fn(&str) -> Option<&'a Value>, fps: i64) -> Option<[i64; 4]> {
    let number = |key: &str| match get(key)? { Value::Int(n) => Some(*n), _ => None };
    let on = |key: &str| matches!(get(key), Some(Value::Bool(true)));
    if !on("DimBuffs") || matches!(get("KeepEffects"), Some(Value::List(ids)) if ids.contains(&Value::Int(42))) {
        return Some([100; 4]);
    }
    let mut groups = match get("Preset")?.as_str()? {
        "Custom" => [number("Self")?, number("Party")?, number("Guild")?, number("Others")?],
        "Normal" => [100, 90, 80, 70],
        "WoE" => [100, 65, 40, 15],
        "MVP" => [100, 85, 60, 30],
        "Minimal" => [100, 30, 20, 10],
        _ => return None,
    };
    let custom = match get("EffectOpacity") {
        Some(Value::List(items)) => super::catalog::percent(items, 42),
        _ => None,
    };
    let buffs = custom.unwrap_or(number("BuffsPercent")?).clamp(0, 100);
    let target = number("TargetFPS")?.clamp(15, 240);
    let distance = (15 - number("FadeStart")?.clamp(1, 30)).clamp(0, 10);
    let combine = |a: i64, b: i64| if b == 0 { 0 } else { ((a * b + 50) / 100).max(1) };
    for (index, group) in groups.iter_mut().enumerate() {
        let mut p = (*group).clamp(10, 100);
        if index != 0 {
            if on("Adaptive") && target > fps {
                p = ((p * (fps * 100 / target).max(50) + 50) / 100).max(10);
            }
            if on("DistanceFade") {
                p = (p as f32 * (1.0 - distance as f32 * 0.075) + 0.5) as i64;
            }
            if on("CrowdMode") { p = combine(p, 50); }
        }
        *group = combine(p, buffs);
    }
    Some(groups)
}

pub(super) fn summary<'a>(ui: &mut Ui, name: &str, get: impl Fn(&str) -> Option<&'a Value>, live: bool) -> i32 {
    use eframe::egui;
    if name != "SmartEffects" || get("Section").is_none() { return 0; }
    let adaptive = matches!(get("Adaptive"), Some(Value::Bool(true)));
    let id = egui::Id::new("smart_effects_preview_fps");
    let (mut simulated, mut fps) = ui.ctx().data_mut(|d| d.get_temp::<(bool, i32)>(id)).unwrap_or((false, 45));
    if get("Section").and_then(Value::as_str) == Some("Automatic") || adaptive {
        ui.horizontal_wrapped(|ui| {
            ui.selectable_value(&mut simulated, false, t!("smart.real"));
            ui.selectable_value(&mut simulated, true, t!("smart.simulate"));
        });
        if simulated {
            ui.horizontal_wrapped(|ui| {
                ui.add(egui::Slider::new(&mut fps, 1..=240).suffix(" FPS"));
                for rate in [15, 30, 45, 60, 120] {
                    ui.selectable_value(&mut fps, rate, rate.to_string());
                }
            });
            if !adaptive {
                ui.small(t!("smart.enable"));
            } else if !live {
                ui.small(t!("smart.estimate_only"));
            }
        }
        ui.ctx().data_mut(|d| d.insert_temp(id, (simulated, fps)));
    }
    let rate = if adaptive && simulated { fps } else { 0 };
    let sample = if rate == 0 { 30 } else { rate };
    let Some(levels) = estimate(get, sample.into()) else { return rate };
    ui.push_id("blessing_estimate", |ui| {
        ui.collapsing(t!("smart.blessing"), |ui| {
            ui.label(eframe::egui::RichText::new(t!("smart.scenario", fps = sample)).small().color(theme::SOFT));
            let groups = ["Self", "Party", "Guild", "Others"];
            let count = if ui.available_width() >= 680.0 { 4 } else if ui.available_width() >= 330.0 { 2 } else { 1 };
            for (keys, values) in groups.chunks(count).zip(levels.chunks(count)) {
                ui.columns(count, |columns| {
                    for ((key, p), col) in keys.iter().zip(values).zip(columns) {
                        let label = setting_text(name, key, "label", key).trim_end_matches(" (%)");
                        col.label(eframe::egui::RichText::new(format!("{label}  {p}%")).color(theme::TEXT));
                        col.add(eframe::egui::ProgressBar::new(*p as f32 / 100.0)
                            .desired_height(6.0).fill(theme::ACCENT_FILL));
                    }
                });
            }
        });
    });
    rate
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::path::Path;
    use ro_plugins_core::manifest::Manifest;

    fn fixture() -> Manifest {
        Manifest::parse(Path::new("SmartEffects.toml"), include_str!("../../../../../../Plugins/Graphics/SmartEffects/plugin.toml")).unwrap()
    }

    #[test]
    fn visibility_tracks_section_and_toggle_without_touching_other_plugins() {
        let plugin = fixture();
        let support = Value::Str("Support".into());
        let off = Value::Bool(false);
        let value = |key: &str| match key {
            "Section" => Some(&support),
            "DimHealing" => Some(&off),
            _ => plugin.setting(key).map(Setting::current),
        };
        let healing = plugin.setting("HealingPercent").unwrap();
        assert!(!visible("SmartEffects", healing, value));
        assert!(visible("Other", healing, value));
        assert!(visible("SmartEffects", plugin.setting("BuffsPercent").unwrap(), value));
        assert!(!visible("SmartEffects", plugin.setting("HitsPercent").unwrap(), value));
        let preset = Value::Str("WoE".into());
        assert!(!visible("SmartEffects", plugin.setting("Self").unwrap(), |k| {
            if k == "Preset" { Some(&preset) } else { plugin.setting(k).map(Setting::current) }
        }));
        let automatic = Value::Str("Automatic".into());
        for key in ["TargetFPS", "SmoothAdaptive", "FadeStart", "CrowdRadius"] {
            let item = plugin.setting(key).unwrap();
            assert!(!visible("SmartEffects", item, |k| {
                if k == "Section" { Some(&automatic) } else { plugin.setting(k).map(Setting::current) }
            }), "{key}");
        }
    }

    #[test]
    fn opacity_slider_drafts_while_dragging_and_commits_on_release() {
        use super::super::{Edit, egui, setting_field};
        use egui::{Event, Modifiers, PointerButton, RawInput, pos2};
        let plugin = fixture();
        let setting = plugin.setting("GroundPercent").unwrap();
        let ctx = egui::Context::default();
        let mut value = setting.default.clone();
        let mut frame = |events| {
            let mut edit = Edit::None;
            let input = RawInput {
                screen_rect: Some(egui::Rect::from_min_max(pos2(0., 0.), pos2(720., 140.))),
                events, ..Default::default()
            };
            let mut output = ctx.run_ui(input, |ui| {
                edit = setting_field(ui, &plugin.name, setting, &mut value, true, None, None);
            });
            output.textures_delta.clear();
            (edit, value.clone())
        };
        let button = |x, pressed| Event::PointerButton {
            pos: pos2(x, 30.), button: PointerButton::Primary, pressed, modifiers: Modifiers::NONE,
        };
        frame(vec![]);
        frame(vec![Event::PointerMoved(pos2(622., 30.)), button(622., true)]);
        let (edit, low) = frame(vec![Event::PointerMoved(pos2(500., 30.))]);
        assert!(matches!(edit, Edit::Draft));
        assert_eq!(low, Value::Int(35));
        let (edit, high) = frame(vec![Event::PointerMoved(pos2(716., 30.))]);
        assert!(matches!(edit, Edit::Draft));
        assert_eq!(high, Value::Int(100));
        assert!(matches!(frame(vec![button(716., false)]).0, Edit::Commit));
    }

    #[test]
    fn reset_reaches_saved_values_on_other_pages() {
        let mut plugin = fixture();
        assert!(!can_reset(&plugin.name, &plugin.settings, &[]));
        plugin.settings.iter_mut().find(|s| s.key == "HitsPercent").unwrap().value = Some(Value::Int(15));
        let shown: Vec<_> = plugin.settings.iter()
            .filter(|s| visible(&plugin.name, s, |key| plugin.setting(key).map(Setting::current))).collect();
        assert!(shown.iter().all(|s| s.key != "HitsPercent"));
        assert!(can_reset(&plugin.name, &plugin.settings, &shown));
        assert!(!can_reset("Other", &plugin.settings, &shown));
    }

    #[test]
    fn preview_rate_only_affects_other_players_with_adaptive_enabled() {
        let mut m = fixture();
        let levels = |m: &Manifest, fps| estimate(|k| m.setting(k).map(Setting::current), fps).unwrap();
        assert_eq!(levels(&m, 15), [100; 4]);
        m.settings.iter_mut().find(|s| s.key == "Adaptive").unwrap().value = Some(Value::Bool(true));
        for (fps, p) in [(1, 50), (15, 50), (30, 50), (45, 75), (60, 100), (120, 100), (240, 100)] {
            assert_eq!(levels(&m, fps), [100, p, p, p]);
        }
        assert!(m.setting("SimulatedFPS").is_none());
    }

    #[test]
    fn blessing_preserves_self_and_respects_bypass_and_rounding() {
        let mut plugin = fixture();
        let levels = |m: &Manifest| estimate(|k| m.setting(k).map(Setting::current), 30).unwrap();
        let set = |m: &mut Manifest, k: &str, v| m.settings.iter_mut().find(|s| s.key == k).unwrap().value = Some(v);
        assert_eq!(levels(&plugin), [100; 4]);
        set(&mut plugin, "EffectOpacity", Value::List(vec![Value::Str("42=33".into())]));
        assert_eq!(levels(&plugin), [33; 4]);
        set(&mut plugin, "EffectOpacity", Value::List(vec![]));
        set(&mut plugin, "Preset", Value::Str("WoE".into()));
        assert_eq!(levels(&plugin), [100, 65, 40, 15]);
        set(&mut plugin, "Preset", Value::Str("Custom".into()));
        set(&mut plugin, "Others", Value::Int(50));
        set(&mut plugin, "BuffsPercent", Value::Int(50));
        set(&mut plugin, "Adaptive", Value::Bool(true));
        assert_eq!(levels(&plugin), [50, 25, 25, 13]);
        set(&mut plugin, "CrowdMode", Value::Bool(true));
        assert_eq!(levels(&plugin)[3], 7);
        set(&mut plugin, "DistanceFade", Value::Bool(true));
        assert_eq!(levels(&plugin), [50, 4, 4, 2]);
        set(&mut plugin, "BuffsPercent", Value::Int(0));
        assert_eq!(levels(&plugin), [0; 4]);
        set(&mut plugin, "DimBuffs", Value::Bool(false));
        assert_eq!(levels(&plugin), [100; 4]);
        set(&mut plugin, "DimBuffs", Value::Bool(true));
        set(&mut plugin, "KeepEffects", Value::List(vec![Value::Int(42)]));
        assert_eq!(levels(&plugin), [100; 4]);
    }
}

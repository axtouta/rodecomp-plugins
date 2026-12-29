//! The same allowlist drives the DLL and the picker. No raw ID is sent to the game.
use super::{Edit, Ui, Value, egui, theme};
use std::sync::OnceLock;

struct Effect {
    id: i64,
    name: &'static str,
    symbol: &'static str,
    group: &'static str,
}

impl Effect {
    fn matches(&self, query: &str) -> bool {
        if !query.is_empty() && query.bytes().all(|b| b.is_ascii_digit()) {
            return query.parse::<i64>() == Ok(self.id);
        }
        query.is_empty() || self.name.to_ascii_lowercase().contains(query)
            || self.symbol.to_ascii_lowercase().contains(query)
    }
}

fn effects() -> &'static [Effect] {
    static ALL: OnceLock<Vec<Effect>> = OnceLock::new();
    ALL.get_or_init(|| {
        let mut rows = Vec::new();
        for line in include_str!("../../../../../../Plugins/Graphics/SmartEffects/Catalog.inc").lines() {
            let Some((_, fields)) = line.split_once('(') else { continue };
            let mut fields = fields.trim_end_matches(')').splitn(4, ", ");
            let symbol = fields.next().unwrap();
            let id = fields.next().unwrap().parse().unwrap();
            let group = fields.next().unwrap();
            let name = fields.next().unwrap().trim_matches('"');
            rows.push(Effect { id, name, symbol, group });
        }
        rows.sort_by_key(|e| e.name);
        rows
    })
}

// Only route effects that GraphicsDemo.cpp can actually reproduce on this scene.
fn preview_key(id: i64) -> Option<&'static str> {
    Some(match id {
        42 => "DimBuffs", 245 => "DimHits", 312 => "DimHealing", 158 => "DimLevelUp",
        369 => "DimAuras", 305 => "DimCrafting", 87 => "DimDebuffs", 1003 => "DimTints",
        752 => "DimAfterimages", 200 => "DimLevelAuras",
        2411 => "FootprintsPercent", 2412 => "DimFootprints",
        _ => return None,
    })
}

// The editor appends the most recently adjusted rule. Keep its matching
// scene on screen when the host reloads the edited list.
pub(super) fn focus<'a>(name: &str, key: &'a str, value: &Value) -> &'a str {
    if name == "SmartEffects" && key == "EffectOpacity" && let Value::List(items) = value
        && let Some((id, _)) = items.last().and_then(rule) && let Some(scene) = preview_key(id) {
        return scene;
    }
    key
}

fn rule(item: &Value) -> Option<(i64, i64)> {
    let (id, value) = item.as_str()?.split_once('=')?;
    if !id.bytes().chain(value.bytes()).all(|b| b.is_ascii_digit()) { return None; }
    let (id, value) = (id.parse().ok()?, value.parse::<i64>().ok()?);
    (value <= 100).then_some((id, value))
}

pub(super) fn percent(items: &[Value], id: i64) -> Option<i64> {
    let (_, p) = items.iter().rev().filter_map(rule).find(|(key, _)| *key == id)?;
    Some(p)
}

fn update(items: &mut Vec<Value>, id: i64, p: Option<i64>) {
    items.retain(|v| rule(v).is_none_or(|(key, _)| key != id));
    if let Some(p) = p { items.push(Value::Str(format!("{id}={p}"))); }
}

#[derive(Clone, Default, PartialEq)]
struct Filter {
    query: String,
    group: String,
    changed: bool,
}

pub(super) struct Catalog {
    groups: std::collections::BTreeMap<&'static str, (String, bool, i64)>,
    kept: Vec<Value>,
    selected: i64,
    live: bool,
    pub preview: Option<&'static str>,
}

impl Catalog {
    pub fn new<'a>(name: &str, section: &str, get: impl Fn(&str) -> Option<&'a Value>, live: bool) -> Option<Self> {
        if name != "SmartEffects" || section != "Catalog" { return None; }
        let Value::List(kept) = get("KeepEffects")? else { return None };
        let mut groups = std::collections::BTreeMap::new();
        for e in effects() {
            groups.entry(e.group).or_insert_with(|| {
                let key = e.group[..1].to_uppercase() + &e.group[1..];
                let on = matches!(get(&format!("Dim{key}")), Some(Value::Bool(true)));
                let p = match get(&format!("{key}Percent")) { Some(Value::Int(n)) => *n, _ => 100 };
                let label = super::setting_text(name, &format!("Dim{key}"), "label", &key).to_owned();
                (label, on, p)
            });
        }
        Some(Self { groups, kept: kept.clone(), selected: 42, live, preview: None })
    }

    pub fn picker(&mut self, ui: &mut Ui, items: &mut Vec<Value>) -> Edit {
        let id = ui.id().with("effect_picker");
        let saved = ui.data_mut(|d| d.get_temp::<(Filter, i64)>(id));
        let (mut filter, mut selected) = saved.clone().unwrap_or((Filter::default(), 42));
        ui.horizontal_wrapped(|ui| {
            ui.add(egui::TextEdit::singleline(&mut filter.query).desired_width(185.0).hint_text(t!("catalog.search")));
            let title = self.groups.get(filter.group.as_str()).map_or(t!("catalog.all"), |item| item.0.as_str());
            egui::ComboBox::from_id_salt("type").selected_text(title).show_ui(ui, |ui| {
                ui.selectable_value(&mut filter.group, String::new(), t!("catalog.all"));
                for (key, (label, _, _)) in &self.groups {
                    ui.selectable_value(&mut filter.group, key.to_string(), label.as_str());
                }
            });
            ui.checkbox(&mut filter.changed, t!("catalog.changed"));
        });
        let q = filter.query.trim().to_ascii_lowercase();
        let rows: Vec<_> = effects().iter().filter(|e| e.matches(&q)
            && (filter.group.is_empty() || e.group == filter.group)
            && (!filter.changed || percent(items, e.id).is_some() || self.kept.contains(&Value::Int(e.id)))).collect();
        if !rows.iter().any(|e| e.id == selected) {
            selected = rows.first().map_or(-1, |e| e.id);
        }
        let reveal = saved.as_ref().is_none_or(|(old, last)| *old != filter || *last != selected);
        egui::ScrollArea::vertical().id_salt("effects").max_height(154.0).auto_shrink([false, true]).show(ui, |ui| {
            ui.set_min_width(ui.available_width());
            for e in &rows {
                let suffix = if self.kept.contains(&Value::Int(e.id)) { t!("catalog.keep").to_owned() }
                    else { percent(items, e.id).map_or_else(String::new, |p| format!("{p}%")) };
                let text = egui::RichText::new(format!("{}   #{}    {}", e.name, e.id, suffix)).color(theme::TEXT);
                let row = ui.selectable_value(&mut selected, e.id, text)
                    .on_hover_text(e.symbol);
                if reveal && selected == e.id { row.scroll_to_me(Some(egui::Align::Center)); }
            }
        });
        ui.data_mut(|d| d.insert_temp(id, (filter, selected)));
        self.selected = selected;
        let Some(e) = rows.iter().find(|e| e.id == selected) else {
            ui.label(t!("catalog.empty"));
            return Edit::None;
        };
        let (label, on, base) = &self.groups[e.group];
        let protected = self.kept.contains(&Value::Int(selected));
        ui.separator();
        ui.horizontal_wrapped(|ui| {
            ui.strong(format!("{}  #{}", e.name, e.id));
            ui.label(label);
            if self.live && let Some(key) = preview_key(selected) && ui.button(t!("catalog.preview")).clicked() {
                self.preview = Some(key);
            }
        });
        if protected { ui.colored_label(theme::GREEN, t!("catalog.kept")); }
        else if !on { ui.colored_label(theme::AMBER, t!("catalog.off")); }
        let custom = percent(items, selected);
        let mut p = custom.unwrap_or(*base);
        let min = 0;
        let mut edit = Edit::None;
        ui.horizontal_wrapped(|ui| {
            ui.spacing_mut().slider_width = (ui.available_width() - 180.0).clamp(90.0, 340.0);
            let slider = ui.add(egui::Slider::new(&mut p, min..=100).suffix("%"));
            if slider.changed() { update(items, selected, Some(p)); }
            edit = Edit::of(&slider);
            if ui.add_enabled(custom.is_some(), egui::Button::new(format!("{} ({base}%)", t!("catalog.inherit")))).clicked() {
                update(items, selected, None);
                edit = Edit::Commit;
            }
        });
        edit
    }

    pub fn exceptions(&self, ui: &mut Ui, items: &mut Vec<Value>) -> Edit {
        let mut edit = Edit::None;
        if let Some(e) = effects().iter().find(|e| e.id == self.selected) {
            let key = Value::Int(e.id);
            let mut on = items.contains(&key);
            if ui.checkbox(&mut on, format!("{} · {} #{}", t!("catalog.keep"), e.name, e.id)).changed() {
                items.retain(|v| *v != key);
                if on { items.push(key); }
                edit = Edit::Commit;
            }
        }
        ui.horizontal_wrapped(|ui| {
            items.retain(|v| {
                let Value::Int(id) = v else { return true };
                let name = effects().iter().find(|e| e.id == *id).map_or("", |e| e.name);
                let remove = ui.button(format!("{name} #{id}  ×")).on_hover_text(t!("listedit.remove")).clicked();
                if remove { edit = Edit::Commit; }
                !remove
            });
        });
        ui.collapsing(t!("catalog.manual"), |ui| edit.or(super::list_editor(ui, &super::Element::Int, items)));
        edit
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    use std::collections::BTreeSet;

    #[test]
    fn catalog_has_unique_ids_and_searchable_names() {
        let all = effects();
        assert_eq!(all.len(), 98);
        let manifest = ro_plugins_core::manifest::Manifest::parse(std::path::Path::new("SmartEffects.toml"),
            include_str!("../../../../../../Plugins/Graphics/SmartEffects/plugin.toml")).unwrap();
        for effect in all {
            let group = effect.group[..1].to_uppercase() + &effect.group[1..];
            assert!(manifest.setting(&format!("Dim{group}")).is_some());
            assert!(manifest.setting(&format!("{group}Percent")).is_some());
            if let Some(key) = preview_key(effect.id) { assert!(manifest.setting(key).is_some()); }
        }
        assert_eq!(all.iter().map(|e| e.id).collect::<BTreeSet<_>>().len(), all.len());
        assert!(all.iter().all(|e| !e.name.is_empty() && !e.group.is_empty()));
        assert!(all.iter().any(|e| e.id == 42 && e.matches("bless")));
        assert!(all.iter().any(|e| e.id == 312 && e.matches("312")));
        assert!(all.iter().any(|e| e.id == 245 && e.matches("ef_holycross")));
        assert_eq!(all.iter().filter(|e| e.matches("0")).count(), 1);
        assert_eq!(preview_key(312), Some("DimHealing"));
        assert_eq!(preview_key(2412), Some("DimFootprints"));
        assert_eq!(preview_key(2411), Some("FootprintsPercent"));
        let png = Value::List(vec![Value::Str("2411=25".into())]);
        assert_eq!(focus("SmartEffects", "EffectOpacity", &png), "FootprintsPercent");
        assert_eq!(preview_key(158), Some("DimLevelUp"));
        assert_eq!(preview_key(305), Some("DimCrafting"));
        assert_eq!(preview_key(157), None);
        assert_eq!(preview_key(154), None);
        let value = Value::List(vec![Value::Str("42=100".into()), Value::Str("312=50".into())]);
        assert_eq!(focus("SmartEffects", "EffectOpacity", &value), "DimHealing");
        assert_eq!(focus("Other", "EffectOpacity", &value), "EffectOpacity");
    }

    #[test]
    fn last_valid_rule_wins_and_reset_preserves_unrelated_entries() {
        let mut items = ["42=0", "99999=75", "42=43", "42=-1", "42=101", "42=+5", "312=60"]
            .map(|s| Value::Str(s.into())).to_vec();
        assert_eq!(percent(&items, 42), Some(43));
        update(&mut items, 42, Some(0));
        assert_eq!(percent(&items, 42), Some(0));
        update(&mut items, 42, None);
        assert_eq!(percent(&items, 42), None);
        assert_eq!(percent(&items, 312), Some(60));
        assert!(items.contains(&Value::Str("99999=75".into())));
        assert!(!effects().iter().any(|e| matches!(e.id, 89 | 90 | 92 | 338 | 371 | 582)));
    }
}

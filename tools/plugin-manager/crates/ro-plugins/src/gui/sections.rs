//! Section selection is UI state shared by both settings views, never a draft.
use super::{Setting, Ui};
use eframe::egui;

pub(super) fn select(ui: &mut Ui, plugin: &str, settings: &[Setting]) -> String {
    let mut names = Vec::new();
    for s in settings {
        if !s.section.is_empty() && !names.contains(&s.section.as_str()) {
            names.push(s.section.as_str());
        }
    }
    let Some(&first) = names.first() else { return String::new() };
    let id = egui::Id::new(("plugin_sections", plugin));
    let mut current = ui.ctx().data_mut(|d| d.get_temp::<String>(id))
        .filter(|s| names.contains(&s.as_str())).unwrap_or_else(|| first.to_owned());
    if names.len() > 1 {
        ui.horizontal_wrapped(|ui| {
            for name in names {
                let key = format!("{plugin}.section.{}", crate::i18n::choice_key(name));
                ui.selectable_value(&mut current, name.to_owned(), crate::i18n::plugin_text(&key, name));
            }
        });
        ui.ctx().data_mut(|d| d.insert_temp(id, current.clone()));
    }
    current
}

pub(super) fn includes(section: &str, setting: &Setting) -> bool {
    setting.section.is_empty() || setting.section == section
}

#[cfg(test)]
mod tests {
    use super::*;
    use ro_plugins_core::manifest::Manifest;
    use std::path::Path;

    #[test]
    fn unrelated_plugin_can_mix_grouped_and_shared_controls() {
        let manifest = Manifest::parse(Path::new("Example.toml"), r#"name = "Example"
category = "Graphics"
version = "1.0.0"
[settings.Shared]
type = "bool"
default = true
[settings.A]
section = "First"
type = "bool"
default = false
[settings.B]
section = "Second"
type = "int"
default = 15
"#).unwrap();
        let visible = |tab| manifest.settings.iter().filter(|s| includes(tab, s)).map(|s| s.key.as_str()).collect::<Vec<_>>();
        assert_eq!(visible("First"), ["Shared", "A"]);
        assert_eq!(visible("Second"), ["Shared", "B"]);
        assert!(manifest.settings.iter().all(|s| !s.is_changed()));
    }
}

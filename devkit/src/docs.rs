//! The files that are open, with undo.

use crate::lines::Lines;
use crate::project;
use crate::scene::Target;
use crate::style::{self, Block, Node, Path};
use iced::widget::text_editor;
use std::path::PathBuf;
use std::time::SystemTime;

/// A file of the mod. Until it is changed, it may come from the valve folder
#[derive(Default)]
pub struct Place {
    pub path: PathBuf,
    pub dirty: bool,
    time: Option<SystemTime>,
}

impl Place {
    fn load(roots: &[PathBuf], name: &str) -> (Self, String) {
        let path = roots[0].join(name);
        let text = roots.iter().find_map(|r| project::read(&r.join(name))).unwrap_or_default();
        let time = std::fs::metadata(&path).and_then(|m| m.modified()).ok();
        (Self { path, dirty: false, time }, text)
    }

    fn save(&mut self, text: &str) -> Result<(), String> {
        project::write(&self.path, text).map_err(|e| format!("{} couldn't be saved: {e}", self.path.display()))?;
        self.dirty = false;
        self.time = std::fs::metadata(&self.path).and_then(|m| m.modified()).ok();
        Ok(())
    }

    /// Another program has changed it
    pub fn changed(&self) -> bool {
        let now = std::fs::metadata(&self.path).and_then(|m| m.modified()).ok();
        !self.dirty && now.is_some() && now != self.time
    }
}

pub struct LineDoc {
    pub place: Place,
    pub lines: Lines,
}

impl LineDoc {
    pub fn load(roots: &[PathBuf], name: &str) -> Self {
        let (place, text) = Place::load(roots, name);
        Self { place, lines: Lines::parse(&text) }
    }
    pub fn save(&mut self) -> Result<(), String> {
        self.place.save(&self.lines.text())
    }
}

pub struct StyleDoc {
    pub hud: bool,
    pub name: Option<String>,
    pub place: Place,
    pub root: Block,
    /// Everything from the styles this one is based on
    pub bases: Vec<Node>,
    pub base_name: String,
    pub selected: Option<Target>,
    /// While the text has an error, `root` is the last good one
    pub error: Option<style::ParseError>,
    pub editor: text_editor::Content,
    pub as_text: bool,
}

pub fn folder(hud: bool) -> &'static str {
    if hud { "huds" } else { "menus" }
}

impl StyleDoc {
    pub fn load(roots: &[PathBuf], hud: bool, name: Option<String>) -> Self {
        let mut d = Self {
            hud,
            place: Place::default(),
            root: Block::default(),
            bases: vec![],
            base_name: String::new(),
            selected: None,
            error: None,
            editor: text_editor::Content::new(),
            as_text: false,
            name,
        };
        if let Some(n) = &d.name {
            let (place, text) = Place::load(roots, &format!("{}/{n}.txt", folder(hud)));
            d.place = place;
            d.set_text(&text, roots);
            d.as_text = d.error.is_some();
        }
        d
    }

    pub fn text(&self) -> String {
        if self.as_text {
            let mut t = self.editor.text();
            if !t.ends_with('\n') {
                t.push('\n');
            }
            t
        } else {
            style::write(&self.root)
        }
    }

    /// From undo, a file or the text editor
    pub fn set_text(&mut self, text: &str, roots: &[PathBuf]) {
        self.parse(text, roots);
        self.editor = text_editor::Content::with_text(text);
    }

    pub fn parse(&mut self, text: &str, roots: &[PathBuf]) {
        match style::parse(text) {
            Ok(b) => {
                self.root = b;
                self.error = None;
                self.update_bases(roots);
            }
            Err(e) => self.error = Some(e),
        }
        if let Some(Target::Own(p)) = &self.selected
            && self.root.at(p).is_none_or(|n| n.block.is_none())
        {
            self.selected = None;
        }
    }

    pub fn update_bases(&mut self, roots: &[PathBuf]) {
        fn add(name: &str, folder: &str, roots: &[PathBuf], depth: usize, out: &mut Vec<Node>) {
            let Some(text) = roots.iter().find_map(|r| project::read(&r.join(format!("{folder}/{name}.txt")))) else { return };
            let Ok(b) = style::parse(&text) else { return };
            if let Some(n) = b.nodes.iter().find(|n| n.is("base")).filter(|n| depth < 4 && !n.text().eq_ignore_ascii_case(name)) {
                add(n.text(), folder, roots, depth + 1, out);
            }
            out.extend(b.nodes.into_iter().filter(|n| !n.is("base")));
        }
        let name = self.root.nodes.iter().find(|n| n.is("base")).map_or("", |n| n.text()).to_string();
        self.bases.clear();
        if !name.is_empty() && self.name.as_ref().is_none_or(|n| !n.eq_ignore_ascii_case(&name)) {
            add(&name, folder(self.hud), roots, 0, &mut self.bases);
        }
        self.base_name = name;
    }

    pub fn save(&mut self) -> Result<(), String> {
        if let Some(e) = &self.error {
            return Err(format!("Line {}: {}. The game can't read it until that is fixed", e.line, e.message));
        }
        let text = self.text();
        self.place.save(&text)
    }

    pub fn own(&self) -> Option<&Path> {
        match &self.selected {
            Some(Target::Own(p)) => Some(p),
            _ => None,
        }
    }

    pub fn all(&self) -> Vec<&Node> {
        self.bases.iter().chain(&self.root.nodes).collect()
    }

    pub fn fonts(&self) -> Vec<String> {
        let mut v: Vec<String> = self.all().iter().filter(|n| n.is("font")).map(|n| n.text().to_string()).collect();
        v.dedup();
        v
    }

    /// Puts a new block where the game will understand it. Gives back where it is
    pub fn add(&mut self, parent: &Path, mut node: Node) -> Option<Path> {
        // things that are found by name need their own
        let names: Vec<String> = self.all().iter().filter(|n| n.is(&node.key) && parent.is_empty()).map(|n| n.text().to_lowercase()).collect();
        if let Some(v) = node.value.clone().filter(|v| v.starts_with("new ")) {
            let mut i = 2;
            while names.contains(&node.text().to_lowercase()) {
                node.value = Some(format!("{v} {i}"));
                i += 1;
            }
        }
        let b = self.root.block_mut(parent)?;
        let at = if parent.is_empty() && (node.is("font") || node.is("palette") || node.is("buttons")) {
            // these have to be above everything that uses them
            let order = |n: &Node| ["title", "description", "base", "palette", "font", "buttons"].iter().position(|k| n.is(k)).unwrap_or(9);
            let own = order(&node);
            b.nodes.iter().rposition(|n| order(n) <= own).map_or(0, |i| i + 1)
        } else {
            b.nodes.len()
        };
        if parent.is_empty() {
            node.lead = vec![String::new()];
        } else if b.nodes.len() > 1 && node.children().len() > 1 {
            b.one_line = false;
        }
        b.nodes.insert(at, node);
        Some([parent.as_slice(), &[at]].concat())
    }

    /// Moves a block up or down between its neighbors that are blocks too
    pub fn shift(&mut self, path: &Path, up: bool) -> Option<Path> {
        let (last, parent) = path.split_last()?;
        let b = self.root.block_mut(parent)?;
        let to = if up { (0..*last).rev().find(|i| b.nodes[*i].block.is_some()) } else { (last + 1..b.nodes.len()).find(|i| b.nodes[*i].block.is_some()) }?;
        let n = b.nodes.remove(*last);
        b.nodes.insert(to, n);
        Some([parent, &[to]].concat())
    }

    pub fn remove(&mut self, path: &Path) {
        if let Some((last, parent)) = path.split_last()
            && let Some(b) = self.root.block_mut(parent)
            && *last < b.nodes.len()
        {
            b.nodes.remove(*last);
        }
        self.selected = None;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn doc(text: &str) -> StyleDoc {
        let mut d = StyleDoc::load(&[PathBuf::from("nowhere")], true, None);
        d.set_text(text, &[]);
        d
    }

    #[test]
    fn adding() {
        let mut d = doc("title \"a\"\nfont \"x\" { size 5 }\nbox \"new box\" { x 1 }\n");
        assert_eq!(d.add(&vec![], style::node("font \"y\" { size 9 }")), Some(vec![2]));
        assert_eq!(d.add(&vec![], style::node("box \"new box\" { x 2 }")), Some(vec![4]));
        assert_eq!(d.root.nodes[4].text(), "new box 2");
        assert_eq!(d.shift(&vec![4], true), Some(vec![3]));
        d.remove(&vec![3]);
        assert_eq!(d.text(), "title \"a\"\nfont \"x\" { size 5 }\n\nfont \"y\" { size 9 }\nbox \"new box\" { x 1 }\n");
    }

    #[test]
    fn bad_text_keeps_the_last_picture() {
        let mut d = doc("box \"b\" { x 1 }\n");
        d.parse("box \"b\" { x 1", &[]);
        assert!(d.error.is_some() && d.root.nodes.len() == 1);
        assert!(d.save().is_err());
    }
}

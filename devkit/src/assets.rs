//! Pictures, sprites and fonts, found in the same folders as in the game.

use crate::scene::Rgba;
use iced::widget::image::Handle;
use std::cell::RefCell;
use std::collections::HashMap;
use std::path::{Path, PathBuf};

#[derive(Clone, Debug, PartialEq)]
pub struct Pic {
    pub file: PathBuf,
    /// Frame of a sprite, None for a normal picture
    pub frame: Option<usize>,
    pub x: u32,
    pub y: u32,
    pub w: u32,
    pub h: u32,
}

struct Pixels {
    w: u32,
    h: u32,
    rgba: Vec<u8>,
}

type Key = (PathBuf, Option<usize>, [u32; 4], Rgba);

#[derive(Default)]
pub struct Assets {
    /// The mod first, Half-Life last
    pub roots: Vec<PathBuf>,
    pixels: RefCell<HashMap<(PathBuf, Option<usize>), Option<Pixels>>>,
    found: RefCell<HashMap<String, Option<Pic>>>,
    handles: RefCell<HashMap<Key, Handle>>,
    /// Widths of letters, shared with `Fonts`
    pub fonts: Option<std::rc::Rc<Fonts>>,
}

impl Assets {
    pub fn new(roots: Vec<PathBuf>) -> Self {
        Self { roots, ..Self::default() }
    }

    pub fn advance(&self, f: &crate::scene::Font, c: char) -> f32 {
        match (&self.fonts, f.face) {
            (Some(fonts), Some(face)) => (fonts.advance(face.id, c) * f.em).round(),
            _ => f.em / 2.,
        }
    }

    pub fn find(&self, path: &str) -> Option<PathBuf> {
        if path.is_empty() || path.contains("..") {
            return None;
        }
        self.roots.iter().map(|r| r.join(path)).find(|p| p.is_file())
    }

    pub fn exists(&self, path: &str) -> bool {
        self.find(path).is_some()
    }

    fn cached(&self, key: String, make: impl FnOnce() -> Option<Pic>) -> Option<Pic> {
        if let Some(p) = self.found.borrow().get(&key) {
            return p.clone();
        }
        let p = make();
        self.found.borrow_mut().insert(key, p.clone());
        p
    }

    /// A picture with or without its ending
    pub fn pic(&self, path: &str) -> Option<Pic> {
        self.cached(format!("pic {path}"), || {
            let file = self.find(path).filter(|p| image::ImageFormat::from_path(p).is_ok()).or_else(|| {
                let stem = path.rsplit_once('.').map_or(path, |(s, _)| s);
                ["png", "tga", "bmp", "dds"].iter().find_map(|e| self.find(&format!("{stem}.{e}")).or_else(|| self.find(&format!("{path}.{e}"))))
            })?;
            let (w, h) = self.size(&file, None)?;
            Some(Pic { file, frame: None, x: 0, y: 0, w, h })
        })
    }

    fn size(&self, file: &Path, frame: Option<usize>) -> Option<(u32, u32)> {
        let mut all = self.pixels.borrow_mut();
        let p = all.entry((file.to_path_buf(), frame)).or_insert_with(|| match frame {
            Some(f) => load_sprite(&std::fs::read(file).ok()?, f),
            None => {
                let img = image::open(file).ok()?.to_rgba8();
                Some(Pixels { w: img.width(), h: img.height(), rgba: img.into_raw() })
            }
        });
        p.as_ref().map(|p| (p.w, p.h))
    }

    /// A sprite listed in a text file such as sprites/hud.txt
    fn listed(&self, list: &str, name: &str) -> Option<Pic> {
        self.cached(format!("{list} {name}"), || {
            let text = String::from_utf8_lossy(&std::fs::read(self.find(list)?).ok()?).into_owned();
            let line = text.lines().map(|l| l.split_whitespace().collect::<Vec<_>>()).find(|l| l.len() >= 7 && l[0].eq_ignore_ascii_case(name) && l[1] == "640")?;
            let n = |i: usize| line[i].parse::<u32>().ok();
            let file = self.find(&format!("sprites/{}.spr", line[2]))?;
            let (w, h) = self.size(&file, Some(0))?;
            let (x, y) = (n(3)?, n(4)?);
            (x < w && y < h).then_some(())?;
            Some(Pic { file, frame: Some(0), x, y, w: n(5)?.min(w - x), h: n(6)?.min(h - y) })
        })
    }

    pub fn sprite(&self, name: &str) -> Option<Pic> {
        if let Some(side) = name.strip_prefix("pain_").and_then(|n| n.parse::<usize>().ok()) {
            return self.cached(name.to_string(), || {
                let file = self.find("sprites/640_pain.spr")?;
                let (w, h) = self.size(&file, Some(side))?;
                Some(Pic { file, frame: Some(side), x: 0, y: 0, w, h })
            });
        }
        self.listed("sprites/hud.txt", name)
    }

    pub fn weapon_sprite(&self, weapon: &str, name: &str) -> Option<Pic> {
        self.listed(&format!("sprites/{weapon}.txt"), name)
    }

    /// iced can't color pictures, so every color gets its own copy
    pub fn handle(&self, pic: &Pic, color: Rgba) -> Option<Handle> {
        let key = (pic.file.clone(), pic.frame, [pic.x, pic.y, pic.w, pic.h], color);
        if let Some(h) = self.handles.borrow().get(&key) {
            return Some(h.clone());
        }
        self.size(&pic.file, pic.frame)?;
        let all = self.pixels.borrow();
        let p = all.get(&(pic.file.clone(), pic.frame))?.as_ref()?;
        let mut out = Vec::with_capacity((pic.w * pic.h * 4) as usize);
        for y in pic.y..pic.y + pic.h {
            for x in pic.x..pic.x + pic.w {
                let i = ((y * p.w + x) * 4) as usize;
                for c in 0..4 {
                    out.push((p.rgba[i + c] as u32 * color[c] as u32 / 255) as u8);
                }
            }
        }
        let h = Handle::from_rgba(pic.w, pic.h, out);
        let mut handles = self.handles.borrow_mut();
        if handles.len() > 300 {
            handles.clear();
        }
        handles.insert(key, h.clone());
        Some(h)
    }
}

/// Sprites of Half-Life are added to the picture, so brightness becomes opacity
fn load_sprite(d: &[u8], frame: usize) -> Option<Pixels> {
    let int = |o: usize| Some(i32::from_le_bytes(d.get(o..o + 4)?.try_into().ok()?));
    if d.get(..4)? != b"IDSP" || int(4)? != 2 {
        return None;
    }
    let colors = u16::from_le_bytes(d.get(40..42)?.try_into().ok()?) as usize;
    let palette = d.get(42..42 + colors * 3)?;
    let mut at = 42 + colors * 3;
    for i in 0..int(28)? as usize {
        if int(at)? != 0 {
            return None; // groups aren't used by HUDs
        }
        let (w, h) = (int(at + 12)?, int(at + 16)?);
        if !(1..=4096).contains(&w) || !(1..=4096).contains(&h) {
            return None;
        }
        at += 20;
        let data = d.get(at..at + (w * h) as usize)?;
        if i == frame {
            let mut rgba = Vec::with_capacity(data.len() * 4);
            for &p in data {
                let c = palette.get(p as usize * 3..p as usize * 3 + 3)?;
                rgba.extend([255, 255, 255, *c.iter().max()?]);
            }
            return Some(Pixels { w: w as u32, h: h as u32, rgba });
        }
        at += data.len();
    }
    None
}

/// Sizes of letters, the same way as Windows measures them for the game
pub struct Fonts {
    db: fontdb::Database,
    files: HashMap<PathBuf, String>,
    faces: RefCell<HashMap<(String, u16, bool), Option<Face>>>,
    advances: RefCell<HashMap<(fontdb::ID, char), f32>>,
}

#[derive(Clone, Copy, Debug)]
pub struct Face {
    pub id: fontdb::ID,
    /// Height of a line for a letter size of 1
    pub cell: f32,
}

impl Fonts {
    pub fn new() -> Self {
        let mut db = fontdb::Database::new();
        db.load_system_fonts();
        Self { db, files: HashMap::new(), faces: RefCell::default(), advances: RefCell::default() }
    }

    pub fn families(&self) -> Vec<String> {
        let mut v: Vec<String> = self.db.faces().filter_map(|f| f.families.first().map(|f| f.0.clone())).collect();
        v.sort_by_key(|s| s.to_lowercase());
        v.dedup();
        v
    }

    /// The name inside a font file. The bytes are returned the first time, for the renderer
    pub fn add_file(&mut self, path: &Path) -> Option<(String, Option<Vec<u8>>)> {
        if let Some(name) = self.files.get(path) {
            return Some((name.clone(), None));
        }
        let data = std::fs::read(path).ok()?;
        let ids = self.db.load_font_source(fontdb::Source::Binary(std::sync::Arc::new(data.clone())));
        let name = self.db.face(*ids.first()?)?.families.first()?.0.clone();
        self.files.insert(path.to_path_buf(), name.clone());
        self.faces.borrow_mut().clear();
        Some((name, Some(data)))
    }

    pub fn face(&self, family: &str, weight: u16, italic: bool) -> Option<Face> {
        *self.faces.borrow_mut().entry((family.to_lowercase(), weight, italic)).or_insert_with(|| {
            let name = self.db.faces().find_map(|f| f.families.iter().find(|n| n.0.eq_ignore_ascii_case(family)).map(|n| n.0.clone()))?;
            let id = self.db.query(&fontdb::Query {
                families: &[fontdb::Family::Name(&name)],
                weight: fontdb::Weight(weight),
                style: if italic { fontdb::Style::Italic } else { fontdb::Style::Normal },
                ..fontdb::Query::default()
            })?;
            let cell = self.db.with_face_data(id, |data, index| {
                let f = ttf_parser::Face::parse(data, index).ok()?;
                let up = f.units_per_em() as f32;
                let os2 = f.tables().os2;
                let (a, d) = os2.map_or((f.ascender(), -f.descender()), |t| (t.windows_ascender(), -t.windows_descender()));
                Some((a as f32 + d as f32) / up)
            })??;
            Some(Face { id, cell })
        })
    }

    pub fn advance(&self, id: fontdb::ID, c: char) -> f32 {
        *self.advances.borrow_mut().entry((id, c)).or_insert_with(|| {
            self.db
                .with_face_data(id, |data, index| {
                    let f = ttf_parser::Face::parse(data, index).ok()?;
                    let g = f.glyph_index(c).unwrap_or_default();
                    Some(f.glyph_hor_advance(g)? as f32 / f.units_per_em() as f32)
                })
                .flatten()
                .unwrap_or(0.5)
        })
    }
}

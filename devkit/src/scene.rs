//! Turns a menu or a HUD into rectangles, texts and pictures on a screen.
//! Follows MenuStyle.cpp, HudStyle.cpp and StyledMain.cpp of the game.

use crate::assets::{Assets, Fonts, Pic};
use crate::style::{Block, Node, Path};
use std::collections::BTreeMap;

pub type Rgba = [u8; 4];
const WHITE: Rgba = [255; 4];

#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Rect {
    pub x: f32,
    pub y: f32,
    pub w: f32,
    pub h: f32,
}

impl Rect {
    pub fn new(x: f32, y: f32, w: f32, h: f32) -> Self {
        Self { x, y, w, h }
    }
    pub fn has(&self, x: f32, y: f32) -> bool {
        x >= self.x && y >= self.y && x < self.x + self.w && y < self.y + self.h
    }
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Side {
    Left,
    Right,
    Top,
    Bottom,
}

#[derive(Clone, Debug)]
pub struct Font {
    pub name: String,
    pub family: String,
    pub weight: u16,
    pub italic: bool,
    /// Pixels: height of a line and size of a letter
    pub tall: f32,
    pub em: f32,
    pub spacing: f32,
    pub glow: f32,
    pub face: Option<crate::assets::Face>,
}

#[derive(Clone, Debug)]
pub enum Item {
    Rect { r: Rect, c: Rgba, round: f32 },
    Border { r: Rect, c: Rgba, round: f32, width: f32 },
    Text { x: f32, y: f32, text: String, font: Font, c: Rgba, shadow: bool },
    Pic { r: Rect, pic: Pic, c: Rgba },
    Fade { r: Rect, c: Rgba, from: Side },
    Vignette { r: Rect, c: Rgba },
}

#[derive(Clone, Debug, PartialEq)]
pub enum Target {
    Own(Path),
    /// From the style this one is based on
    Base(usize),
}

#[derive(Clone, Debug)]
pub struct Hit {
    pub target: Target,
    pub r: Rect,
    pub parent: Rect,
}

#[derive(Default)]
pub struct Scene {
    pub w: f32,
    pub h: f32,
    pub items: Vec<Item>,
    /// From back to front
    pub hits: Vec<Hit>,
    pub problems: Vec<String>,
}

pub struct Weapon {
    pub id: &'static str,
    pub name: &'static str,
    slot: usize,
    clip: f32,
    ammo: f32,
    ammo2: f32,
}

pub const WEAPONS: &[Weapon] = &[
    Weapon { id: "weapon_crowbar", name: "Crowbar", slot: 0, clip: 0., ammo: 0., ammo2: 0. },
    Weapon { id: "weapon_9mmhandgun", name: "9mm pistol", slot: 1, clip: 17., ammo: 250., ammo2: 0. },
    Weapon { id: "weapon_357", name: ".357 magnum", slot: 1, clip: 6., ammo: 36., ammo2: 0. },
    Weapon { id: "weapon_9mmAR", name: "MP5", slot: 2, clip: 50., ammo: 250., ammo2: 10. },
    Weapon { id: "weapon_shotgun", name: "Shotgun", slot: 2, clip: 8., ammo: 125., ammo2: 0. },
    Weapon { id: "weapon_rpg", name: "Rocket launcher", slot: 3, clip: 1., ammo: 5., ammo2: 0. },
    Weapon { id: "weapon_gauss", name: "Tau cannon", slot: 3, clip: 0., ammo: 100., ammo2: 0. },
    Weapon { id: "weapon_handgrenade", name: "Grenade", slot: 4, clip: 0., ammo: 10., ammo2: 0. },
];

pub const VALUES: &[&str] = &[
    "health", "max_health", "armor", "max_armor", "clip", "max_clip", "ammo", "max_ammo", "ammo2", "max_ammo2", "uses_clip", "uses_ammo", "uses_ammo2",
    "flashlight", "flashlight_on", "suit", "weapon", "slot", "speed", "train", "zoomed", "on_target", "selecting", "hurt", "dead", "singleplayer",
    "multiplayer", "time",
];

/// What the player has in the preview
#[derive(Clone, Debug)]
pub struct Test {
    pub values: BTreeMap<&'static str, f32>,
    pub weapon: usize,
    pub page: String,
    pub in_game: bool,
    pub multiplayer: bool,
    pub game: String,
}

impl Default for Test {
    fn default() -> Self {
        let mut values: BTreeMap<_, _> = VALUES.iter().map(|v| (*v, 0.)).collect();
        for (k, v) in [("health", 82.), ("max_health", 100.), ("armor", 45.), ("max_armor", 100.), ("flashlight", 70.), ("suit", 1.), ("singleplayer", 1.), ("time", 83.), ("ammo2", 2.)] {
            values.insert(k, v);
        }
        let mut t = Self { values, weapon: 3, page: String::new(), in_game: false, multiplayer: false, game: "My mod".into() };
        t.set_weapon(3);
        t
    }
}

impl Test {
    pub fn set_weapon(&mut self, i: usize) {
        let w = &WEAPONS[i];
        self.weapon = i;
        let some = |f: f32| if f > 0. { 1. } else { 0. };
        for (k, v) in [
            ("weapon", 1.),
            ("slot", w.slot as f32 + 1.),
            ("uses_clip", some(w.clip)),
            ("uses_ammo", some(w.ammo)),
            ("uses_ammo2", some(w.ammo2)),
            ("max_clip", w.clip),
            ("max_ammo", w.ammo),
            ("max_ammo2", w.ammo2),
            ("clip", (w.clip * 0.64).round()),
            ("ammo", (w.ammo * 0.48).round()),
        ] {
            self.values.insert(k, v);
        }
    }

    fn get(&self, v: &str) -> f32 {
        self.values.get(v).copied().unwrap_or(0.)
    }

    /// Nothing to show, like the clip of a crowbar
    fn is_there(&self, v: &str) -> bool {
        match v {
            "clip" | "max_clip" => self.get("uses_clip") > 0.,
            "ammo" | "max_ammo" => self.get("uses_ammo") > 0.,
            "ammo2" | "max_ammo2" => self.get("uses_ammo2") > 0.,
            _ => true,
        }
    }

    fn max_of(&self, v: &str) -> f32 {
        let max = self.get(&format!("max_{v}"));
        if max > 0. {
            return max;
        }
        match v {
            "health" | "max_health" | "armor" | "max_armor" | "flashlight" => 100.,
            "slot" | "train" => 5.,
            "speed" => 320.,
            "time" => 60.,
            _ => 1.,
        }
    }
}

// ---------------------------------------------------------------- values

#[derive(Clone, Copy, Default)]
pub struct Anchor {
    pub left: bool,
    pub right: bool,
    pub top: bool,
    pub bottom: bool,
}

impl Anchor {
    pub fn parse(s: &str) -> Self {
        let mut a = Self::default();
        for w in s.split([' ', ',', '\t']) {
            match w.to_ascii_lowercase().as_str() {
                "left" => a.left = true,
                "right" => a.right = true,
                "top" => a.top = true,
                "bottom" => a.bottom = true,
                _ => {}
            }
        }
        a
    }

    fn of(n: &Node, default: &str) -> Self {
        Self::parse(n.get("anchor").unwrap_or(default))
    }

    fn place(self, x: f32, y: f32, w: f32, h: f32, p: Rect) -> Rect {
        let x = match self {
            Self { right: true, .. } => p.x + p.w - w - x,
            Self { left: true, .. } => p.x + x,
            _ => x + p.x + ((p.w - w) / 2.).trunc(),
        };
        let y = match self {
            Self { bottom: true, .. } => p.y + p.h - h - y,
            Self { top: true, .. } => p.y + y,
            _ => y + p.y + ((p.h - h) / 2.).trunc(),
        };
        Rect::new(x, y, w, h)
    }
}

pub fn number(s: &str) -> f32 {
    let end = s.trim().find(|c: char| !(c.is_ascii_digit() || matches!(c, '.' | '-' | '+'))).unwrap_or(s.trim().len());
    s.trim()[..end].parse().unwrap_or(0.)
}

pub fn truth(s: &str) -> bool {
    s.is_empty() || number(s) as i32 != 0 || ["yes", "true", "on"].iter().any(|w| s.eq_ignore_ascii_case(w))
}

/// A color without the palette
pub fn plain_color(s: &str) -> Option<Rgba> {
    if let Some(hex) = s.strip_prefix('#') {
        let v = u32::from_str_radix(hex, 16).ok()?;
        return match hex.len() {
            6 => Some([(v >> 16) as u8, (v >> 8) as u8, v as u8, 255]),
            8 => Some([(v >> 24) as u8, (v >> 16) as u8, (v >> 8) as u8, v as u8]),
            _ => None,
        };
    }
    if s.eq_ignore_ascii_case("none") {
        return Some([0; 4]);
    }
    let n: Vec<i32> = s.split_whitespace().map_while(|w| w.parse().ok()).collect();
    (n.len() >= 3).then(|| {
        let c = |i: usize| n.get(i).map_or(255, |v| (*v).clamp(0, 255) as u8);
        [c(0), c(1), c(2), c(3)]
    })
}

pub fn palette_color(palette: &[(String, Rgba)], s: &str) -> Option<Rgba> {
    for (name, c) in palette {
        if s.len() >= name.len() && s.is_char_boundary(name.len()) && s[..name.len()].eq_ignore_ascii_case(name) {
            let rest = &s[name.len()..];
            if rest.is_empty() {
                return Some(*c);
            }
            if let Some(a) = rest.strip_prefix(' ') {
                return Some([c[0], c[1], c[2], number(a).clamp(0., 255.) as u8]);
            }
        }
    }
    plain_color(s)
}

fn fade(c: Rgba, f: f32) -> Rgba {
    [c[0], c[1], c[2], (c[3] as f32 * f.clamp(0., 1.)) as u8]
}

fn letters(s: &str, case: Option<&str>) -> String {
    match case {
        Some("upper") => s.to_ascii_uppercase(),
        Some("lower") => s.to_ascii_lowercase(),
        _ => s.to_string(),
    }
}

// ---------------------------------------------------------------- drawing

pub struct Input<'a> {
    pub bases: &'a [Node],
    pub root: &'a Block,
    pub assets: &'a Assets,
    pub fonts: &'a Fonts,
    /// Family names of font files
    pub font_files: &'a std::collections::HashMap<String, String>,
    pub test: &'a Test,
    pub size: (f32, f32),
    /// Shown as if the mouse was over it
    pub focus: Option<&'a [usize]>,
}

struct Ctx<'a> {
    i: &'a Input<'a>,
    s: f32,
    palette: Vec<(String, Rgba)>,
    fonts: Vec<Font>,
    out: Scene,
}

pub fn palette(nodes: &[&Node]) -> Vec<(String, Rgba)> {
    let mut p: Vec<(String, Rgba)> = vec![];
    for n in nodes.iter().filter(|n| n.is("palette")) {
        for c in n.children() {
            let col = palette_color(&p, c.text()).unwrap_or([255, 0, 255, 255]);
            match p.iter_mut().find(|e| e.0.eq_ignore_ascii_case(&c.key)) {
                Some(e) => e.1 = col,
                None => p.push((c.key.clone(), col)),
            }
        }
    }
    p
}

type Top<'a> = Vec<(Target, &'a Node)>;

impl<'a> Ctx<'a> {
    fn new(i: &'a Input<'a>) -> (Self, Top<'a>) {
        let mut top: Top = i.bases.iter().enumerate().map(|(n, b)| (Target::Base(n), b)).collect();
        top.extend(i.root.nodes.iter().enumerate().map(|(n, b)| (Target::Own(vec![n]), b)));
        let all: Vec<&Node> = top.iter().map(|t| t.1).collect();
        let mut ctx = Self {
            i,
            s: i.size.1 / 768.,
            palette: palette(&all),
            fonts: vec![],
            out: Scene { w: i.size.0, h: i.size.1, ..Scene::default() },
        };
        for n in all.iter().filter(|n| n.is("font")) {
            ctx.add_font(n);
        }
        if ctx.fonts.is_empty() {
            ctx.add_font(&Node::default());
        }
        (ctx, top)
    }

    fn problem(&mut self, s: String) {
        if !self.out.problems.contains(&s) {
            self.out.problems.push(s);
        }
    }

    fn add_font(&mut self, n: &Node) {
        let old = self.fonts.iter().position(|f| f.name.eq_ignore_ascii_case(n.text()));
        let old_font = old.map(|o| self.fonts[o].clone());
        let mut family = old_font.as_ref().map_or("Trebuchet MS".to_string(), |f| f.family.clone());
        for c in n.children() {
            if c.is("face") {
                family = c.text().into();
            } else if c.is("file") {
                match self.i.font_files.get(c.text()) {
                    Some(f) => family = f.clone(),
                    None => self.problem(format!("There is no font file \"{}\"", c.text())),
                }
            }
        }
        let weight = n.get("weight").map_or(old_font.as_ref().map_or(500, |f| f.weight), |w| number(w).clamp(100., 1000.) as u16);
        let italic = n.get("italic").map_or(old_font.as_ref().is_some_and(|f| f.italic), truth);
        let mut face = self.i.fonts.face(&family, weight, italic);
        if face.is_none() {
            self.problem(format!("Windows has no font called \"{family}\", another one is used"));
            family = "Trebuchet MS".into();
            face = self.i.fonts.face(&family, weight, italic).or_else(|| self.i.fonts.face("Arial", weight, italic));
        }
        let tall = n.get("size").map(|s| (number(s).clamp(6., 200.) * self.s).trunc().max(10.));
        let tall = tall.or(old_font.as_ref().map(|f| f.tall)).unwrap_or_else(|| (26. * self.s).trunc());
        let or = |k: &str, f: fn(&Font) -> f32| n.get(k).map_or(old_font.as_ref().map_or(0., f), |v| number(v) * self.s);
        let font = Font {
            name: n.text().into(),
            family,
            weight,
            italic,
            tall,
            em: tall / face.map_or(1.2, |f| f.cell),
            spacing: or("spacing", |f| f.spacing).trunc(),
            glow: or("glow", |f| f.glow),
            face,
        };
        match old {
            Some(o) => self.fonts[o] = font,
            None => self.fonts.push(font),
        }
    }

    fn font(&mut self, name: Option<&str>) -> Option<Font> {
        let name = name.unwrap_or("");
        if name.is_empty() {
            return self.fonts.first().cloned();
        }
        let f = self.fonts.iter().find(|f| f.name.eq_ignore_ascii_case(name)).cloned();
        if f.is_none() {
            self.problem(format!("There is no font called \"{name}\" in this file"));
            return self.fonts.first().cloned();
        }
        f
    }

    fn width(&self, f: &Font, text: &str) -> f32 {
        let line = |l: &str| {
            let n = l.chars().count() as f32;
            l.chars().map(|c| f.face.map_or(f.em / 2., |face| (self.i.fonts.advance(face.id, c) * f.em).round())).sum::<f32>() + f.spacing * (n - 1.).max(0.)
        };
        text.split('\n').map(line).fold(0., f32::max)
    }

    fn color(&mut self, s: &str) -> Rgba {
        palette_color(&self.palette, s).unwrap_or_else(|| {
            self.problem(format!("\"{s}\" is not a color"));
            [255, 0, 255, 255]
        })
    }

    fn color_of(&mut self, n: &Node, key: &str, default: Rgba) -> Rgba {
        n.get(key).map_or(default, |v| self.color(v))
    }

    /// Units or percent of a side
    fn len(&self, s: Option<&str>, side: f32) -> f32 {
        let Some(s) = s else { return 0. };
        let v = number(s);
        if s.trim().ends_with('%') { (v * 0.01 * side + 0.5).trunc() } else { (v * self.s).round() }
    }

    fn rect(&mut self, r: Rect, c: Rgba, round: f32) {
        if c[3] > 0 && r.w > 0. && r.h > 0. {
            let round = round.min(r.w.min(r.h) / 2.);
            self.out.items.push(Item::Rect { r, c, round: if round < 2. { 0. } else { round } });
        }
    }

    fn text(&mut self, font: &Font, x: f32, y: f32, text: &str, c: Rgba, shadow: bool) {
        for (i, l) in text.split('\n').enumerate() {
            self.out.items.push(Item::Text { x, y: y + i as f32 * font.tall, text: l.into(), font: font.clone(), c, shadow });
        }
    }

    fn pic(&mut self, pic: Option<Pic>, r: Rect, c: Rgba) {
        if let Some(pic) = pic
            && c[3] > 0
            && r.w > 0.
            && r.h > 0.
        {
            self.out.items.push(Item::Pic { r, pic, c });
        }
    }

    fn pic_fit(&mut self, pic: Option<Pic>, r: Rect, c: Rgba) {
        let Some(p) = pic else { return };
        let scale = (r.w / p.w as f32).min(r.h / p.h as f32);
        let (w, h) = (p.w as f32 * scale, p.h as f32 * scale);
        self.pic(Some(p), Rect::new(r.x + (r.w - w) / 2., r.y + (r.h - h) / 2., w, h), c);
    }

    fn find_pic(&mut self, path: &str) -> Option<Pic> {
        let p = self.i.assets.pic(path);
        if p.is_none() && !path.is_empty() {
            self.problem(format!("There is no picture \"{path}\" (png, tga, bmp or dds)"));
        }
        p
    }

    fn hit(&mut self, target: &Target, r: Rect, parent: Rect) {
        self.out.hits.push(Hit { target: target.clone(), r, parent });
    }

    fn screen(&self) -> Rect {
        Rect::new(0., 0., self.out.w, self.out.h)
    }

    /// None when it shows something that isn't there
    fn expand(&mut self, s: &str) -> Option<String> {
        let t = self.i.test;
        let mut out = String::new();
        let mut rest = s;
        while let Some(i) = rest.find('%') {
            out.push_str(&rest[..i]);
            let after = &rest[i + 1..];
            let Some(end) = after.find('%').filter(|e| *e > 0) else {
                out.push('%');
                rest = after;
                continue;
            };
            let name = &after[..end];
            let (key, digits) = name.split_once(':').map_or((name, 0), |(k, d)| (k, number(d) as usize));
            let value = match key.to_ascii_lowercase().as_str() {
                "cvar" => Some("0".to_string()),
                "game" => Some(t.game.clone()),
                "style" => Some("Style".into()),
                "weapon" => Some(WEAPONS[t.weapon].name.into()),
                "weapon_id" => Some(WEAPONS[t.weapon].id.into()),
                k if VALUES.contains(&k) => {
                    if !t.is_there(k) {
                        return None;
                    }
                    let v = t.get(k) as i32;
                    Some(if k == "time" && digits == 0 { format!("{}:{:02}", v / 60, v % 60) } else { format!("{v:0digits$}", digits = digits.min(9)) })
                }
                _ => None,
            };
            match value {
                Some(v) => {
                    out.push_str(&v);
                    rest = &after[end + 1..];
                }
                None => {
                    out.push('%');
                    rest = after;
                }
            }
        }
        out.push_str(rest);
        Some(out)
    }

    /// "suit !zoomed health<=25"
    fn check(&mut self, cond: Option<&str>) -> bool {
        let mut ok = true;
        for w in cond.unwrap_or("").split([' ', ',', '\t']).filter(|w| !w.is_empty() && !w.eq_ignore_ascii_case("always")) {
            let (not, w) = w.strip_prefix('!').map_or((false, w), |w| (true, w));
            let at = w.find(['<', '>', '=', '!']).unwrap_or(w.len());
            let (name, rest) = w.split_at(at);
            let name = name.to_ascii_lowercase();
            if !VALUES.contains(&name.as_str()) {
                self.problem(format!("There is no value called \"{name}\""));
                continue;
            }
            let v = self.i.test.get(&name);
            let op = rest.trim_end_matches(|c: char| !matches!(c, '<' | '>' | '=' | '!'));
            let n = rest[op.len()..].parse::<f32>();
            if !rest.is_empty() && n.is_err() {
                self.problem(format!("\"{w}\" needs a number after it, without spaces, like health<=25"));
            }
            let n = n.unwrap_or(0.);
            ok &= match op {
                "<" => v < n,
                "<=" => v <= n,
                ">" => v > n,
                ">=" => v >= n,
                "=" | "==" => v == n,
                "!=" | "!" => v != n,
                _ if not => v <= 0.,
                _ => v > 0.,
            };
        }
        ok
    }

    // ------------------------------------------------------------ HUD

    fn element(&mut self, target: &Target, n: &Node, parent: Rect, alpha: f32) {
        let cond = n.get("when");
        if !self.check(cond) {
            return;
        }
        let kind = n.key.to_ascii_lowercase();
        let value = n.get("value").map(str::to_ascii_lowercase);
        if let Some(v) = &value {
            if !VALUES.contains(&v.as_str()) {
                self.problem(format!("There is no value called \"{v}\""));
                return;
            }
            if !self.i.test.is_there(v) {
                return;
            }
        } else if kind == "bar" || kind == "number" {
            self.problem(format!("A {kind} needs a value, such as health"));
            return;
        }

        let mut w = self.len(n.get("width"), parent.w);
        let mut h = self.len(n.get("height"), parent.h);
        let mut text = String::new();
        let mut font = None;
        let mut pic = None;
        match kind.as_str() {
            "text" => {
                let Some(t) = self.expand(n.get("text").unwrap_or("")).filter(|t| !t.is_empty()) else { return };
                text = letters(&t, n.get("case"));
                let Some(f) = self.font(n.get("font")) else { return };
                w = self.width(&f, &text);
                h = f.tall * text.split('\n').count() as f32;
                font = Some(f);
            }
            "number" => {
                let digits = number(n.get("digits").unwrap_or("0")).clamp(0., 6.) as usize;
                text = format!("{:0digits$}", self.i.test.get(value.as_deref().unwrap_or("")).max(0.) as i32);
                if h == 0. {
                    h = (32. * self.s).trunc();
                }
                let Some(p) = self.i.assets.sprite("number_0") else { return };
                w = (text.len() as f32 * h * p.w as f32 / p.h as f32).trunc();
            }
            "image" => {
                let sprite = n.get("sprite").filter(|s| !s.is_empty());
                pic = match sprite {
                    Some(s) => {
                        let p = self.i.assets.sprite(s);
                        if p.is_none() {
                            self.problem(format!("There is no sprite \"{s}\" in sprites/hud.txt"));
                        }
                        p
                    }
                    None => {
                        let Some(path) = self.expand(n.get("file").unwrap_or("")) else { return };
                        if path.is_empty() {
                            self.problem("An image has no file and no sprite".into());
                        }
                        self.find_pic(&path)
                    }
                };
                let (iw, ih) = pic.as_ref().map_or((48., 48.), |p| (p.w as f32, p.h as f32));
                (w, h) = match (w, h) {
                    (0., 0.) => ((iw * self.s).trunc(), (ih * self.s).trunc()),
                    (0., h) => ((h * iw / ih).trunc(), h),
                    (w, 0.) => (w, (w * ih / iw).trunc()),
                    (w, h) => {
                        let scale = (w / iw).min(h / ih);
                        ((iw * scale).trunc(), (ih * scale).trunc())
                    }
                };
            }
            _ => {
                if w == 0. {
                    w = parent.w;
                }
                if h == 0. {
                    h = parent.h;
                }
            }
        }

        let (x, y) = (self.len(n.get("x"), parent.w), self.len(n.get("y"), parent.h));
        let r = Anchor::of(n, "left top").place(x, y, w, h, parent);

        let mut color = self.color_of(n, "color", WHITE);
        let mut back = self.color_of(n, "back_color", [0; 4]);
        let mut border = self.color_of(n, "border_color", [0; 4]);
        for st in n.children().iter().filter(|c| c.is("state")) {
            if self.check(st.value.as_deref()) {
                color = self.color_of(st, "color", color);
                back = self.color_of(st, "back_color", back);
                border = self.color_of(st, "border_color", border);
            }
        }
        color = fade(color, alpha);
        self.hit(target, r, parent);

        match kind.as_str() {
            "group" => {
                for (i, c) in n.children().iter().enumerate() {
                    if is_element(&c.key) {
                        let t = match target {
                            Target::Own(p) => Target::Own([p.as_slice(), &[i]].concat()),
                            Target::Base(b) => Target::Base(*b),
                        };
                        self.element(&t, c, r, alpha);
                    }
                }
            }
            "vignette" => self.out.items.push(Item::Vignette { r, c: color }),
            "text" => {
                let f = font.unwrap();
                let shadow = n.get("shadow").is_some_and(truth);
                self.text(&f, r.x, r.y, &text, color, shadow);
            }
            "number" => {
                let dw = (w / text.len() as f32).trunc();
                for (i, c) in text.chars().enumerate() {
                    self.pic(self.i.assets.sprite(&format!("number_{c}")), Rect::new(r.x + i as f32 * dw, r.y, dw, h), color);
                }
            }
            "box" => {
                let round = n.get("round").map_or(0., number) * self.s;
                self.rect(r, color, round);
                let b = n.get("border").map_or(0., number);
                if b > 0. && border[3] > 0 {
                    let width = (b * self.s + 0.5).trunc().max(1.);
                    self.out.items.push(Item::Border { r, c: fade(border, alpha), round: round.min(w.min(h) / 2.), width });
                }
            }
            "image" => match pic {
                Some(p) => self.pic(Some(p), r, color),
                None => self.out.items.push(Item::Border { r, c: [255, 0, 255, 200], round: 0., width: 2. }),
            },
            "bar" => self.bar(n, r, color, back, alpha, value.as_deref().unwrap_or("")),
            _ => {}
        }
    }

    fn bar(&mut self, n: &Node, r: Rect, color: Rgba, back: Rgba, alpha: f32, value: &str) {
        let t = self.i.test;
        let direction = n.get("direction").unwrap_or("right").to_ascii_lowercase();
        let across = direction == "left" || direction == "right";
        let flip = direction == "left" || direction == "up";
        let max = n.get("max").map(number).filter(|m| *m > 0.).unwrap_or_else(|| t.max_of(value));
        let part = (t.get(value) / max).clamp(0., 1.);
        let length = if across { r.w } else { r.h };
        let back_image = n.get("back_image").filter(|s| !s.is_empty());
        let images = [back_image, n.get("image").filter(|s| !s.is_empty())];
        let back = if back_image.is_some() && back[3] == 0 { WHITE } else { back };

        for (i, (part, col)) in [(1., fade(back, alpha)), (part, color)].into_iter().enumerate() {
            let mut size = (length * part + 0.5).trunc();
            if i == 1 && t.get(value) > 0. {
                size = size.max(1.);
            }
            if size <= 0. {
                continue;
            }
            if let Some(path) = images[i] {
                if let Some(mut p) = self.find_pic(path) {
                    let whole = if across { p.w } else { p.h };
                    let cut = ((whole as f32 * size / length) as u32).max(1);
                    let mut to = r;
                    if across {
                        if flip {
                            p.x = p.w - cut;
                            to.x += r.w - size;
                        }
                        p.w = cut;
                        to.w = size;
                    } else {
                        if flip {
                            p.y = p.h - cut;
                            to.y += r.h - size;
                        }
                        p.h = cut;
                        to.h = size;
                    }
                    self.pic(Some(p), to, col);
                }
                continue;
            }
            let count = n.get("segments").map_or(1., number).clamp(1., 200.);
            let gap = if count > 1. { (n.get("gap").map_or(0., number) * self.s).trunc().max(1.) } else { 0. };
            let one = (length - gap * (count - 1.)) / count;
            for j in 0..count as usize {
                let j = j as f32;
                let a = (j * (one + gap) + 0.5).trunc();
                let mut b = (j * (one + gap) + one + 0.5).trunc();
                b = if count > 1. { a + ((b - a) * (part * count - j).clamp(0., 1.)).trunc() } else { size };
                if b <= a {
                    continue;
                }
                let bar = match (across, flip) {
                    (true, true) => Rect::new(r.x + r.w - b, r.y, b - a, r.h),
                    (true, false) => Rect::new(r.x + a, r.y, b - a, r.h),
                    (false, true) => Rect::new(r.x, r.y + r.h - b, r.w, b - a),
                    (false, false) => Rect::new(r.x, r.y + a, r.w, b - a),
                };
                self.rect(bar, col, 0.);
            }
        }
    }

    fn weapons(&mut self, target: &Target, n: &Node) {
        let t = self.i.test;
        let num = |k: &str, d: f32| n.get(k).map_or(d, number) * self.s;
        let yes = |k: &str, d: bool| n.get(k).map_or(d, truth);
        let (slot_w, slot_h) = (num("slot_width", 44.).trunc(), num("slot_height", 44.).trunc());
        let (wpn_w, wpn_h) = (num("weapon_width", 150.).trunc(), num("weapon_height", 60.).trunc());
        let (gap, round) = (num("spacing", 6.).trunc(), num("round", 0.).trunc());
        let list = n.get("layout").is_some_and(|l| l.eq_ignore_ascii_case("list"));
        let down = n.get("direction").is_some_and(|l| l.eq_ignore_ascii_case("down"));
        let (names, icons, bars) = (yes("names", false), yes("icons", true), yes("ammo_bars", false));
        if !(yes("always", false) || t.get("selecting") > 0.) || !self.check(n.get("when")) {
            return;
        }
        let color = self.color_of(n, "color", [255, 255, 255, 190]);
        let active_color = self.color_of(n, "active_color", WHITE);
        let box_color = self.color_of(n, "box_color", [0, 0, 0, 110]);
        let active_box = self.color_of(n, "active_box_color", [0, 0, 0, 170]);
        let number_color = self.color_of(n, "number_color", WHITE);
        let bar_color = self.color_of(n, "bar_color", [255, 255, 255, 120]);
        let font = self.font(n.get("number_font"));
        let name_font = self.font(n.get("name_font"));
        let case = n.get("case");

        let active_slot = WEAPONS[t.weapon].slot;
        let most = WEAPONS.iter().filter(|w| w.slot == active_slot).count() as f32;
        let (count, slots) = (WEAPONS.len() as f32, 5.);
        let (w, h) = match (list, down) {
            (true, true) => (wpn_w, count * (wpn_h + gap) - gap),
            (true, false) => (count * (wpn_w + gap) - gap, wpn_h),
            (false, true) => (slot_w + gap + wpn_w, slots * (slot_h + gap) - gap),
            (false, false) => ((slots - 1.) * (slot_w + gap) + wpn_w, slot_h + most * (wpn_h + gap)),
        };
        let screen = self.screen();
        let anchor = Anchor::of(n, "top");
        let y = n.get("y").or(Some("24"));
        let r = anchor.place(self.len(n.get("x"), screen.w), self.len(y, screen.h), w, h, screen);
        self.hit(target, r, screen);
        let (mut x, mut y) = (r.x, r.y);
        let right = down && anchor.right;

        for slot in 0..if list { 1 } else { 5 } {
            let on_slot = slot == active_slot;
            let (mut wx, mut wy) = (x, y);
            if !list {
                let bw = if on_slot && !down { wpn_w } else { slot_w };
                let bx = if right { x + wpn_w + gap } else { x };
                self.rect(Rect::new(bx, y, bw, slot_h), if on_slot { active_box } else { box_color }, round);
                if let Some(f) = &font {
                    let s = (slot + 1).to_string();
                    let c = fade(number_color, if on_slot { 1. } else { 0.75 });
                    self.text(&Font { glow: 0., ..f.clone() }, bx + ((slot_w - self.width(f, &s)) / 2.).trunc(), y + ((slot_h - f.tall) / 2.).trunc(), &s, c, false);
                }
                wx = if down { if right { x } else { x + slot_w + gap } } else { x };
                wy = if down { y } else { y + slot_h + gap };
                if down {
                    y += slot_h + gap;
                } else {
                    x += bw + gap;
                }
                if !on_slot {
                    continue;
                }
                if down {
                    wy = wy.min(screen.h - most * (wpn_h + gap)).max(0.);
                }
            }
            for (i, wp) in WEAPONS.iter().enumerate() {
                if !list && wp.slot != slot {
                    continue;
                }
                let on = i == t.weapon;
                let c = if on { active_color } else { color };
                let pad = (wpn_h / 12.).trunc().max(1.);
                let name_h = if names { name_font.as_ref().map_or(0., |f| f.tall) } else { 0. };
                self.rect(Rect::new(wx, wy, wpn_w, wpn_h), if on { active_box } else { box_color }, round);
                if icons {
                    let p = self.i.assets.weapon_sprite(wp.id, if on { "weapon_s" } else { "weapon" });
                    self.pic_fit(p, Rect::new(wx + pad, wy + pad, wpn_w - pad * 2., wpn_h - pad * 2. - name_h), c);
                }
                if let Some(f) = name_font.as_ref().filter(|_| names) {
                    let s = letters(wp.name, case);
                    let mut nx = ((wpn_w - self.width(f, &s)) / 2.).trunc();
                    if !icons && anchor.right {
                        nx = nx * 2. - pad * 3.;
                    } else if !icons && anchor.left {
                        nx = pad * 3.;
                    }
                    let ny = if icons { wy + wpn_h - name_h - (pad / 2.).trunc() } else { wy + ((wpn_h - name_h) / 2.).trunc() };
                    self.text(&Font { glow: 0., ..f.clone() }, wx + nx, ny, &s, c, false);
                }
                if bars && wp.ammo > 0. {
                    let (bh, bw) = ((3. * self.s).trunc().max(1.), wpn_w - round * 2.);
                    self.rect(Rect::new(wx + round, wy + wpn_h - bh, bw, bh), fade(bar_color, 0.3), 0.);
                    self.rect(Rect::new(wx + round, wy + wpn_h - bh, bw * 0.48, bh), bar_color, 0.);
                }
                if list && !down {
                    wx += wpn_w + gap;
                } else {
                    wy += wpn_h + gap;
                }
            }
        }
    }

    fn pickups(&mut self, target: &Target, n: &Node) {
        let num = |k: &str, d: f32| n.get(k).map_or(d, number) * self.s;
        let (h, pad, spacing, round) = (num("height", 28.).trunc(), num("padding", 0.).trunc(), num("spacing", 6.), num("round", 0.));
        let names = n.get("names").is_some_and(truth);
        let font = self.font(n.get("font"));
        let tall = font.as_ref().map_or(0., |f| f.tall);
        let row_h = h.max(tall) + pad * 2.;
        let step = (row_h + spacing).trunc() * if n.get("direction").is_some_and(|d| d.eq_ignore_ascii_case("down")) { 1. } else { -1. };
        let color = self.color_of(n, "color", WHITE);
        let box_color = self.color_of(n, "box_color", [0; 4]);
        let most = n.get("max").map_or(8., number).max(1.) as usize;
        let screen = self.screen();
        let a = self.i.assets;
        let list = [("Battery", 0, a.sprite("item_battery")), ("Medkit", 0, a.sprite("item_healthkit")), ("", 20, a.weapon_sprite("weapon_9mmAR", "ammo"))];
        for (row, (name, count, icon)) in list.into_iter().take(most).enumerate() {
            let w = icon.as_ref().map_or(0., |p| (h * p.w as f32 / p.h as f32).trunc());
            let s = if count > 0 { format!("+{count}") } else if names || icon.is_none() { name.into() } else { String::new() };
            let s = letters(&s, n.get("case"));
            let tw = font.as_ref().filter(|_| !s.is_empty()).map_or(0., |f| self.width(f, &s));
            let space = if tw > 0. && w > 0. { (8. * self.s).trunc() } else { 0. };
            let all = w + space + tw + pad * 2.;
            let x = self.len(n.get("x").or(Some("30")), screen.w);
            let mut r = Anchor::of(n, "right").place(x, self.len(n.get("y"), screen.h), all, row_h, screen);
            r.y += row as f32 * step;
            self.rect(r, box_color, round);
            if tw > 0. {
                self.text(&Font { glow: 0., ..font.clone().unwrap() }, r.x + pad, r.y + ((row_h - tall) / 2.).trunc(), &s, color, false);
            }
            self.pic(icon, Rect::new(r.x + pad + tw + space, r.y + ((row_h - h) / 2.).trunc(), w, h), color);
            self.hit(target, r, screen);
        }
    }

    fn crosshair(&mut self, target: &Target, n: &Node) {
        let t = self.i.test;
        if t.get("dead") > 0. || !self.check(n.get("when")) {
            return;
        }
        let (cx, cy) = ((self.out.w / 2.).trunc(), (self.out.h / 2.).trunc());
        let mut color = self.color_of(n, "color", WHITE);
        if t.get("on_target") > 0. {
            color = self.color_of(n, "target_color", color);
        }
        let num = |k: &str, d: f32| n.get(k).map_or(d, number);
        let file = n.get("file").filter(|f| !f.is_empty());
        let style = if file.is_some() { "image".to_string() } else { n.get("style").unwrap_or("cross").to_ascii_lowercase() };
        let size = (num("size", 8.) * self.s).trunc();
        let screen = self.screen();
        if style == "weapon" {
            let p = self.i.assets.weapon_sprite(WEAPONS[t.weapon].id, "crosshair");
            if let Some(p) = p {
                let scale = num("scale", 1.);
                let (w, h) = (p.w as f32 * scale, p.h as f32 * scale);
                let r = Rect::new(cx - w / 2., cy - h / 2., w, h);
                self.pic(Some(p), r, color);
                self.hit(target, r, screen);
            }
            return;
        }
        if style == "image" {
            let Some(path) = self.expand(file.unwrap_or("")) else { return };
            let r = Rect::new(cx - size / 2., cy - size / 2., size, size);
            let p = self.find_pic(&path);
            self.pic(p, r, color);
            self.hit(target, r, screen);
            return;
        }
        let th = (num("thickness", 2.) * self.s + 0.5).trunc().max(1.);
        let gap = ((num("gap", 5.) + num("spread", 0.) * (t.get("speed") / 320.).clamp(0., 1.5)) * self.s).trunc();
        let (x, y) = (cx - (th / 2.).trunc(), cy - (th / 2.).trunc());
        let outline = self.color_of(n, "outline_color", [0; 4]);
        for (o, c) in [(1., outline), (0., color)] {
            if c[3] == 0 {
                continue;
            }
            let (long, thick) = (size + o * 2., th + o * 2.);
            if style == "dot" {
                self.rect(Rect::new(cx - (size / 2.).trunc() - o, cy - (size / 2.).trunc() - o, long, long), c, size / 2. + o);
                continue;
            }
            self.rect(Rect::new(x - gap - size - o, y - o, long, thick), c, 0.);
            self.rect(Rect::new(x + th + gap - o, y - o, long, thick), c, 0.);
            self.rect(Rect::new(x - o, y - gap - size - o, thick, long), c, 0.);
            self.rect(Rect::new(x - o, y + th + gap - o, thick, long), c, 0.);
            if n.get("dot").is_some_and(truth) {
                self.rect(Rect::new(x - o, y - o, thick, thick), c, 0.);
            }
        }
        let reach = if style == "dot" { size / 2. } else { gap + size }.max(8.);
        self.hit(target, Rect::new(cx - reach, cy - reach, reach * 2., reach * 2.), screen);
    }

    fn damage(&mut self, target: &Target, n: &Node) {
        let t = self.i.test;
        if t.get("hurt") <= 0. {
            return;
        }
        let size = (n.get("size").map_or(48., number) * self.s).trunc();
        let step = (size + n.get("spacing").map_or(6., number) * self.s).trunc();
        let down = !n.get("direction").is_some_and(|d| d.eq_ignore_ascii_case("across"));
        let names = ["dmg_poison", "dmg_rad", "dmg_shock"];
        let all = step * names.len() as f32 - (step - size);
        let screen = self.screen();
        let (w, h) = if down { (size, all) } else { (all, size) };
        let x = self.len(n.get("x").or(Some("30")), screen.w);
        let r = Anchor::of(n, "left").place(x, self.len(n.get("y"), screen.h), w, h, screen);
        let color = self.color_of(n, "color", WHITE);
        for (i, name) in names.iter().enumerate() {
            let at = i as f32 * step;
            let to = if down { Rect::new(r.x, r.y + at, size, size) } else { Rect::new(r.x + at, r.y, size, size) };
            self.pic_fit(self.i.assets.sprite(name), to, color);
        }
        self.hit(target, r, screen);
    }

    fn gradient(&mut self, side: &str, size: Option<&str>, c: Rgba) {
        let a = Anchor::parse(side);
        let (w, h) = (self.out.w, self.out.h);
        let across = !(a.top || a.bottom);
        let size = self.len(size, if across { w } else { h });
        let (r, from) = match a {
            Anchor { top: true, .. } => (Rect::new(0., 0., w, size), Side::Top),
            Anchor { bottom: true, .. } => (Rect::new(0., h - size, w, size), Side::Bottom),
            Anchor { right: true, .. } => (Rect::new(w - size, 0., size, h), Side::Right),
            _ => (Rect::new(0., 0., size, h), Side::Left),
        };
        if c[3] > 0 {
            self.out.items.push(Item::Fade { r, c, from });
        }
    }

    fn pain(&mut self, n: &Node) {
        if self.i.test.get("hurt") <= 0. {
            return;
        }
        let edge = self.color_of(n, "edge_color", [0; 4]);
        let color = self.color_of(n, "color", [255, 40, 20, 255]);
        let size = n.get("size").map_or(64., number) * self.s;
        let dist = n.get("distance").map_or(120., number) * self.s;
        let (cx, cy) = (self.out.w / 2., self.out.h / 2.);
        for (i, side) in ["top", "right", "bottom", "left"].into_iter().enumerate() {
            self.gradient(side, n.get("edge_size").or(Some("25%")), edge);
            if !n.get("arrows").is_none_or(truth) {
                continue;
            }
            if let Some(p) = self.i.assets.sprite(&format!("pain_{i}")) {
                let scale = size / p.w.max(p.h) as f32;
                let (w, h) = (p.w as f32 * scale, p.h as f32 * scale);
                let (dx, dy) = [(0., -dist), (dist, 0.), (0., dist), (-dist, 0.)][i];
                self.pic(Some(p), Rect::new(cx - w / 2. + dx, cy - h / 2. + dy, w, h), color);
            }
        }
    }

    // ------------------------------------------------------------ menu

    fn matches(&self, when: &str) -> bool {
        let t = self.i.test;
        when.split([' ', ',', '\t']).all(|w| match w.to_ascii_lowercase().as_str() {
            "menu" => !t.in_game,
            "game" => t.in_game,
            "singleplayer" => !t.multiplayer,
            "multiplayer" => t.multiplayer,
            "developer" => false,
            _ => true,
        })
    }

    fn menu_elements(&mut self, top: &Top, front: bool) {
        let screen = self.screen();
        for (target, n) in top {
            let kind = n.key.to_ascii_lowercase();
            if !matches!(kind.as_str(), "image" | "text" | "box" | "status") || n.get("front").is_some_and(truth) != front {
                continue;
            }
            let page = n.get("on_page").unwrap_or("");
            if !self.matches(n.get("when").unwrap_or("")) || !(page.eq_ignore_ascii_case(&self.i.test.page) || page.eq_ignore_ascii_case("all")) {
                continue;
            }
            let mut w = self.len(n.get("width"), screen.w);
            let mut h = self.len(n.get("height"), screen.h);
            let (mut pic, mut font, mut text) = (None, None, String::new());
            if kind == "image" {
                pic = self.find_pic(n.get("file").unwrap_or(""));
                let (pw, ph) = pic.as_ref().map_or((96., 96.), |p| (p.w as f32, p.h as f32));
                (w, h) = match (w, h) {
                    (0., 0.) => ((pw * self.s).trunc(), (ph * self.s).trunc()),
                    (0., h) => ((h * pw / ph).trunc(), h),
                    (w, 0.) => (w, (w * ph / pw).trunc()),
                    both => both,
                };
            } else if kind != "box" {
                let Some(f) = self.font(n.get("font")) else { continue };
                text = if kind == "status" { "What the button does".into() } else { self.expand(n.get("text").unwrap_or("")).unwrap_or_default() };
                if text.is_empty() {
                    continue;
                }
                text = letters(&text, n.get("case"));
                w = self.width(&f, &text);
                h = f.tall * text.split('\n').count() as f32;
                font = Some(f);
            }
            let r = Anchor::of(n, "left top").place(self.len(n.get("x"), screen.w), self.len(n.get("y"), screen.h), w, h, screen);
            let c = self.color_of(n, "color", WHITE);
            self.hit(target, r, screen);
            match (kind.as_str(), font) {
                ("image", _) if pic.is_some() => self.pic(pic, r, c),
                ("image", _) => self.out.items.push(Item::Border { r, c: [255, 0, 255, 200], round: 0., width: 2. }),
                ("box", _) => self.rect(r, c, 0.),
                (_, Some(f)) => {
                    let shadow = n.get("shadow").is_some_and(truth);
                    self.text(&f, r.x, r.y, &text, c, shadow);
                }
                _ => {}
            }
        }
    }

    fn list(&mut self, target: &Target, n: &Node, looks: &[&Node]) {
        if !n.get("on_page").unwrap_or("").eq_ignore_ascii_case(&self.i.test.page) || !self.matches(n.get("when").unwrap_or("")) {
            return;
        }
        struct Row<'b> {
            at: usize,
            look: Vec<&'b Node>,
            text: String,
            w: f32,
            h: f32,
            pic: Option<Pic>,
            fixed: bool,
        }
        let screen = self.screen();
        let across = n.get("direction").is_some_and(|d| d.eq_ignore_ascii_case("across"));
        let spacing = (n.get("spacing").map_or(0., number) * self.s).trunc();
        let mut rows: Vec<Row> = vec![];
        for (at, b) in n.children().iter().enumerate().filter(|(_, b)| b.is("button")) {
            let action = b.get("action").unwrap_or("").to_ascii_lowercase();
            let when = b.get("when").unwrap_or(match action.as_str() {
                "save" => "game singleplayer",
                "resume" | "disconnect" => "game",
                "console" => "developer",
                _ => "",
            });
            if !self.matches(when) {
                continue;
            }
            // the button first, then its list, then the look of all buttons
            let mut look = vec![b, n];
            look.extend(looks.iter().rev());
            let get = |k: &str| look.iter().find_map(|l| l.get(k));
            let text = letters(b.text(), get("case"));
            let Some(f) = self.font(get("font")) else { continue };
            let image = get("image").filter(|i| !i.is_empty()).map(str::to_string);
            let height = get("height").map_or(0., number);
            let width = get("width").map(str::to_string);
            let padding = get("padding").map_or(0., number);
            let pic = image.as_ref().and_then(|i| self.find_pic(i));
            let mut w = self.len(width.as_deref(), screen.w);
            let mut h = if height > 0. { (height * self.s).trunc() } else { f.tall };
            if let Some(p) = pic.as_ref().filter(|_| w == 0.) {
                if height <= 0. {
                    h = (p.h as f32 * self.s).trunc();
                }
                w = (h * p.w as f32 / p.h as f32).trunc();
            }
            if w <= 0. {
                w = (self.width(&f, &text) + 2. * padding * self.s).trunc();
            }
            let fixed = width.is_some_and(|w| number(&w) != 0.) || image.is_some();
            rows.push(Row { at, look, text, w, h, pic, fixed });
        }
        let gaps = spacing * (rows.len() as f32 - 1.).max(0.);
        let (sw, sh) = (rows.iter().map(|r| r.w).sum::<f32>() + gaps, rows.iter().map(|r| r.h).sum::<f32>() + gaps);
        let (mw, mh) = (rows.iter().map(|r| r.w).fold(0., f32::max), rows.iter().map(|r| r.h).fold(0., f32::max));
        let (w, h) = if across { (sw, mh) } else { (mw, sh) };
        let r = Anchor::of(n, "left top").place(self.len(n.get("x"), screen.w), self.len(n.get("y"), screen.h), w, h, screen);
        self.hit(target, r, screen);
        let (mut x, mut y) = (r.x, r.y);
        for row in rows {
            let b = if across { Rect::new(x, y + ((h - row.h) / 2.).trunc(), row.w, row.h) } else { Rect::new(x, y, if row.fixed { row.w } else { w }, row.h) };
            if across {
                x += row.w + spacing;
            } else {
                y += row.h + spacing;
            }
            let own = match target {
                Target::Own(p) => Target::Own([p.as_slice(), &[row.at]].concat()),
                Target::Base(b) => Target::Base(*b),
            };
            let focus = matches!((&own, self.i.focus), (Target::Own(p), Some(f)) if p == f);
            self.hit(&own, b, r);
            self.button(&row.look, &row.text, row.pic, b, focus);
        }
    }

    fn button(&mut self, look: &[&Node], text: &str, pic: Option<Pic>, r: Rect, focus: bool) {
        let get = |k: &str| look.iter().find_map(|l| l.get(k));
        let color = get("color").map_or(WHITE, |c| self.color(c));
        let focus_color = get("focus_color").map_or(WHITE, |c| self.color(c));
        let box_color = get("box_color").map_or([0; 4], |c| self.color(c));
        let box_focus = get("box_focus_color").map_or([0; 4], |c| self.color(c));
        let bar_color = get("bar_color").map_or(focus_color, |c| self.color(c));
        let num = |k: &str| get(k).map_or(0., number);
        self.rect(r, if focus && box_focus[3] > 0 { box_focus } else { box_color }, 0.);
        self.pic(pic, r, WHITE);
        if focus && let Some(p) = get("focus_image") {
            let p = self.find_pic(p);
            self.pic(p, r, WHITE);
        }
        let bar = num("bar_size") * self.s;
        if focus && bar > 0. {
            let bar = bar.trunc().max(1.);
            let side = Anchor::parse(get("bar_side").unwrap_or("left"));
            let b = match side {
                Anchor { top: true, .. } => Rect::new(r.x, r.y, r.w, bar),
                Anchor { bottom: true, .. } => Rect::new(r.x, r.y + r.h - bar, r.w, bar),
                Anchor { right: true, .. } => Rect::new(r.x + r.w - bar, r.y, bar, r.h),
                _ => Rect::new(r.x, r.y, bar, r.h),
            };
            self.rect(b, bar_color, 0.);
        }
        let font = get("focus_font").filter(|_| focus).or(get("font"));
        let Some(f) = self.font(font) else { return };
        let (width, pad) = (self.width(&f, text), (num("padding") * self.s).trunc());
        let align = Anchor::parse(get("align").unwrap_or("left"));
        let mut x = match align {
            Anchor { right: true, .. } => r.x + r.w - width - pad,
            Anchor { left: true, .. } => r.x + pad,
            _ => r.x + ((r.w - width) / 2.).trunc(),
        };
        let y = r.y + ((r.h - f.tall) / 2.).trunc();
        let shadow = get("shadow").is_some_and(truth);
        if focus {
            x += num("focus_move") * self.s;
            if let Some(m) = get("focus_marker").filter(|m| !m.is_empty()) {
                self.text(&f, x - self.width(&f, m) - 6. * self.s, y, m, focus_color, shadow);
            }
        }
        self.text(&f, x, y, text, if focus { focus_color } else { color }, shadow);
    }
}

pub fn is_element(key: &str) -> bool {
    ["group", "text", "number", "box", "image", "bar", "vignette"].iter().any(|k| key.eq_ignore_ascii_case(k))
}

/// Settings of several blocks with the same name are put together
fn merged(list: &[(Target, &Node)]) -> Option<(Target, Node)> {
    let (target, last) = list.last()?;
    let mut n = Node { key: last.key.clone(), value: last.value.clone(), ..Node::default() };
    n.block = Some(Block { nodes: list.iter().flat_map(|(_, n)| n.children().iter().cloned()).collect(), ..Block::default() });
    Some((target.clone(), n))
}

pub fn hud(i: &Input) -> Scene {
    let (mut ctx, top) = Ctx::new(i);
    let mut elements: Top = vec![];
    let mut single: BTreeMap<String, Top> = BTreeMap::new();
    for (target, n) in top {
        if is_element(&n.key) {
            let same = elements.iter().position(|(_, e)| !n.text().is_empty() && e.text().eq_ignore_ascii_case(n.text()));
            match same {
                Some(at) => elements[at] = (target, n),
                None => elements.push((target, n)),
            }
        } else if n.is("remove") {
            if single.remove(&n.text().to_ascii_lowercase()).is_none() {
                match elements.iter().rposition(|(_, e)| !n.text().is_empty() && e.text().eq_ignore_ascii_case(n.text())) {
                    Some(at) => {
                        elements.remove(at);
                    }
                    None => ctx.problem(format!("There is nothing called \"{}\" to remove", n.text())),
                }
            }
        } else if ["weapons", "pickups", "crosshair", "damage", "pain", "need_suit"].iter().any(|k| n.is(k)) {
            single.entry(n.key.to_ascii_lowercase()).or_default().push((target, n));
        }
    }
    let needs_suit = single.get("need_suit").and_then(|s| s.last()).is_none_or(|(_, n)| truth(n.text()));
    if needs_suit && i.test.get("suit") <= 0. {
        ctx.problem("This HUD is hidden until the player has the suit (need_suit)".into());
        return ctx.out;
    }
    let get = |k: &str| single.get(k).and_then(|l| merged(l));
    if let Some((_, n)) = get("pain") {
        ctx.pain(&n);
    }
    let screen = ctx.screen();
    for (target, n) in elements {
        ctx.element(&target, n, screen, 1.);
    }
    if let Some((t, n)) = get("crosshair") {
        ctx.crosshair(&t, &n);
    }
    if let Some((t, n)) = get("damage") {
        ctx.damage(&t, &n);
    }
    if let Some((t, n)) = get("pickups") {
        ctx.pickups(&t, &n);
    }
    if let Some((t, n)) = get("weapons") {
        ctx.weapons(&t, &n);
    }
    ctx.out
}

pub fn menu(i: &Input) -> Scene {
    let (mut ctx, top) = Ctx::new(i);
    let mut kept: Top = vec![];
    for (target, n) in top {
        let named = ["list", "image", "text", "box", "status", "remove"].iter().any(|k| n.is(k)) && !n.text().is_empty();
        if named {
            kept.retain(|(_, o)| !(["list", "image", "text", "box", "status"].iter().any(|k| o.is(k)) && o.text().eq_ignore_ascii_case(n.text())));
        }
        if !n.is("remove") {
            kept.push((target, n));
        }
    }

    let screen = ctx.screen();
    let back = kept.iter().rev().find(|(_, n)| n.is("background")).map(|(_, n)| *n);
    let empty = Node::default();
    let b = back.unwrap_or(&empty);
    let color = ctx.color_of(b, "color", [0, 0, 0, 255]);
    // a 3D map hides the color. The game makes a picture of every map it loads
    let map = b.children().iter().find(|m| m.is("map") && i.assets.exists(&format!("maps/{}.bsp", m.text())));
    if !i.test.in_game && map.is_none() {
        ctx.rect(screen, [color[0], color[1], color[2], 255], 0.);
    }
    if let Some(m) = map.filter(|_| !i.test.in_game && b.get("image").is_none()) {
        let shot = ["16x9", "4x3"].iter().map(|r| format!("levelshots/{}_{r}", m.text())).find(|p| i.assets.exists(&format!("{p}.bmp")));
        let pic = shot.and_then(|p| ctx.find_pic(&p));
        ctx.pic(pic, screen, WHITE);
    }
    if !i.test.in_game {
        if let Some(path) = b.get("image") {
            let pic = ctx.find_pic(path);
            if let Some(p) = pic {
                // fills the screen, the rest is cut off
                let scale = (screen.w / p.w as f32).max(screen.h / p.h as f32);
                let (w, h) = ((screen.w / scale) as u32, (screen.h / scale) as u32);
                let cut = Pic { x: (p.w - w.min(p.w)) / 2, y: (p.h - h.min(p.h)) / 2, w: w.min(p.w), h: h.min(p.h), ..p };
                ctx.pic(Some(cut), screen, WHITE);
            }
        }
        for m in b.children().iter().filter(|m| m.is("map")) {
            if !i.assets.exists(&format!("maps/{}.bsp", m.text())) {
                ctx.problem(format!("There is no map \"{}\"", m.text()));
            }
        }
    }
    let tint = if i.test.in_game { ctx.color_of(b, "ingame_tint", [0, 0, 0, 128]) } else { ctx.color_of(b, "tint", [0; 4]) };
    ctx.rect(screen, tint, 0.);
    for g in b.children().iter().filter(|g| g.is("gradient")) {
        let c = ctx.color_of(g, "color", [0, 0, 0, 200]);
        ctx.gradient(g.text(), g.get("size").or(Some("50%")), c);
    }
    let vignette = ctx.color_of(b, "vignette", [0; 4]);
    if vignette[3] > 0 {
        ctx.out.items.push(Item::Vignette { r: screen, c: vignette });
    }
    if let Some(l) = b.get("letterbox").map(number).filter(|l| *l > 0.) {
        let h = (l * ctx.s).trunc();
        ctx.rect(Rect::new(0., 0., screen.w, h), [0, 0, 0, 255], 0.);
        ctx.rect(Rect::new(0., screen.h - h, screen.w, h), [0, 0, 0, 255], 0.);
    }

    ctx.menu_elements(&kept, false);
    let mut looks: Vec<&Node> = vec![];
    let mut buttons = 0;
    for (target, n) in &kept {
        if n.is("buttons") {
            looks.push(n);
        } else if n.is("list") {
            buttons += n.children().iter().filter(|b| b.is("button")).count();
            ctx.list(target, n, &looks);
        }
    }
    if buttons == 0 {
        ctx.problem("A menu without buttons is not used, the game shows its normal menu".into());
    }
    ctx.menu_elements(&kept, true);
    ctx.out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn colors() {
        let p = vec![("box".to_string(), [1, 2, 3, 4]), ("boxlow".to_string(), [5, 6, 7, 8])];
        assert_eq!(palette_color(&p, "boxlow"), Some([5, 6, 7, 8]));
        assert_eq!(palette_color(&p, "box 120"), Some([1, 2, 3, 120]));
        assert_eq!(palette_color(&p, "#ff8000"), Some([255, 128, 0, 255]));
        assert_eq!(palette_color(&p, "1 2"), None);
    }
}

//! Eyetek Devkit: makes the HUD, menu and picture of a mod.
#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod assets;
mod docs;
mod grade;
mod lines;
mod preview;
mod project;
mod scene;
mod schema;
mod style;
mod view;

use assets::{Assets, Fonts};
use docs::{LineDoc, StyleDoc, folder};
use iced::widget::text_editor;
use iced::{Subscription, Task, keyboard};
use project::Game;
use scene::{Hit, Target, Test};
use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::process::Child;
use std::rc::Rc;
use std::time::{Duration, Instant};

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Tab {
    Mod,
    Hud,
    Menu,
    Picture,
    Balance,
}

#[derive(Clone, Copy, Debug, PartialEq)]
enum DocId {
    Hud,
    Menu,
    Picture,
    Fog,
    Skill,
    Gam,
}

#[derive(Clone, Debug)]
pub enum Msg {
    Tab(Tab),
    OpenMod(String),
    NewFolder(String),
    NewTitle(String),
    Create,
    Play,
    PlayMap(String),
    PlayRenderer(Renderer),
    Windowed(bool),
    OpenFolder,
    Save,
    AutoSave(bool),
    Undo,
    Redo,
    Tick,
    Key(keyboard::Event),
    Close,
    // HUD and menu
    Choose(Option<String>),
    NewStyleName(String),
    NewStyleFrom(String),
    NewStyle,
    Select(Option<Target>),
    Grab(Option<Target>, Option<Hit>),
    Drag { dx: f32, dy: f32, resize: bool },
    Drop,
    Set(&'static str, String),
    SetAt(usize, String),
    SetKeyAt(usize, String),
    RemoveAt(usize),
    AddRow(String),
    Rename(String),
    Add(&'static str),
    CopyBase(usize),
    Delete,
    Duplicate,
    Shift(bool),
    AsText(bool),
    Edit(text_editor::Action),
    OpenColor(Option<String>),
    PickPicture(&'static str, Option<usize>),
    TestValue(&'static str, f32),
    TestWeapon(usize),
    TestPage(String),
    TestGame(bool),
    TestMulti(bool),
    ScreenSize(ScreenSize),
    Bright(bool),
    Names(bool),
    // Picture
    Map(String),
    AddMap(String),
    RemoveMap,
    Look(&'static str, Option<String>),
    Fog(Option<String>),
    PickPhoto,
    // Balance and Mod
    Filter(String),
    Skill(String, String),
    Gam(&'static str, String),
    Shot(iced::window::Screenshot),
    TakeShot,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct ScreenSize(pub u32, pub u32);
pub const SIZES: &[ScreenSize] = &[ScreenSize(1920, 1080), ScreenSize(2560, 1440), ScreenSize(3440, 1440), ScreenSize(1600, 900), ScreenSize(1280, 720), ScreenSize(1280, 960)];
impl std::fmt::Display for ScreenSize {
    fn fmt(&self, f: &mut std::fmt::Formatter) -> std::fmt::Result {
        write!(f, "{} x {}", self.0, self.1)
    }
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Renderer {
    Vulkan,
    OpenGl,
    Software,
}
impl std::fmt::Display for Renderer {
    fn fmt(&self, f: &mut std::fmt::Formatter) -> std::fmt::Result {
        f.write_str(match self {
            Self::Vulkan => "Vulkan",
            Self::OpenGl => "OpenGL",
            Self::Software => "Software",
        })
    }
}

/// Everything that belongs to the open mod
pub struct Mod {
    pub name: String,
    pub roots: Vec<PathBuf>,
    pub hud: StyleDoc,
    pub menu: StyleDoc,
    pub picture: LineDoc,
    pub fog: LineDoc,
    pub skill: LineDoc,
    pub gam: LineDoc,
    pub maps: Vec<String>,
    pub assets: Assets,
    undo: Vec<(DocId, String)>,
    redo: Vec<(DocId, String)>,
}

pub struct App {
    pub game: Option<Game>,
    pub open: Option<Mod>,
    pub tab: Tab,
    pub new_folder: String,
    pub new_title: String,
    /// The last thing that happened, and if it is bad news
    pub status: (String, bool),
    pub auto_save: bool,
    pub running: Option<Child>,
    pub play_map: String,
    pub renderer: Renderer,
    pub windowed: bool,
    pub test: Test,
    pub size: ScreenSize,
    pub bright: bool,
    pub names: bool,
    pub open_color: Option<String>,
    pub new_style: String,
    pub new_style_from: String,
    pub map: String,
    pub filter: String,
    pub photo: grade::Photo,
    pub fonts: Rc<Fonts>,
    pub font_files: HashMap<String, String>,
    pub families: Vec<String>,
    grab: Option<Grab>,
    last_edit: Option<(DocId, String, Instant)>,
    last_change: Option<Instant>,
    shot: Option<(PathBuf, Instant)>,
}

struct Grab {
    path: style::Path,
    hit: Hit,
    start: [String; 4],
}

fn main() -> iced::Result {
    iced::application(App::boot, App::update, App::view)
        .title(|a: &App| match &a.open {
            Some(m) => format!("{} - Eyetek Devkit", m.name),
            None => "Eyetek Devkit".into(),
        })
        .theme(|_: &App| view::theme())
        .subscription(App::subscription)
        .window_size((1440., 880.))
        .exit_on_close_request(false)
        .antialiasing(true)
        .run()
}

impl App {
    pub fn new(game: Option<Game>) -> Self {
        let fonts = Fonts::new();
        let status = match &game {
            None => ("The game isn't here. Put this program next to Eyetek.exe or xash3d.exe".to_string(), true),
            Some(g) if g.half_life.is_none() => ("Half-Life wasn't found. Copy its valve folder next to the game, or install it with Steam".into(), true),
            Some(_) => ("Open a mod, or make a new one".into(), false),
        };
        Self {
            game,
            open: None,
            tab: Tab::Mod,
            new_folder: String::new(),
            new_title: String::new(),
            status,
            auto_save: true,
            running: None,
            play_map: String::new(),
            renderer: Renderer::Vulkan,
            windowed: true,
            test: Test::default(),
            size: SIZES[0],
            bright: false,
            names: false,
            open_color: None,
            new_style: String::new(),
            new_style_from: "template".into(),
            map: "default".into(),
            filter: String::new(),
            photo: grade::Photo::hall(),
            families: fonts.families(),
            fonts: Rc::new(fonts),
            font_files: HashMap::new(),
            grab: None,
            last_edit: None,
            last_change: None,
            shot: None,
        }
    }

    /// `--mod name --tab hud --select 3 --shot file.png` is for tests
    fn boot() -> (Self, Task<Msg>) {
        let mut a = Self::new(Game::find());
        let args: Vec<String> = std::env::args().collect();
        let arg = |n: &str| args.iter().position(|a| a == n).and_then(|i| args.get(i + 1)).cloned();
        let mut tasks = vec![];
        if let Some(m) = arg("--create") {
            a.new_folder = m;
            tasks.push(a.update(Msg::Create));
        }
        if let Some(m) = arg("--mod") {
            tasks.push(a.update(Msg::OpenMod(m)));
        }
        if let Some(t) = arg("--tab") {
            a.tab = match t.as_str() {
                "hud" => Tab::Hud,
                "menu" => Tab::Menu,
                "picture" => Tab::Picture,
                "balance" => Tab::Balance,
                _ => Tab::Mod,
            };
        }
        if let Some(s) = arg("--select") {
            let _ = a.update(Msg::Select(Some(Target::Own(s.split('.').filter_map(|n| n.parse().ok()).collect()))));
        }
        a.open_color = arg("--color");
        if let Some(w) = arg("--width").and_then(|w| w.parse().ok()) {
            a.size = SIZES.iter().copied().find(|s| s.0 == w).unwrap_or(a.size);
        }
        for t in arg("--test").iter().flat_map(|t| t.split(',')) {
            if let Some((k, v)) = t.split_once('=') {
                let key = scene::VALUES.iter().find(|n| **n == k);
                if let Some(k) = key {
                    a.test.values.insert(k, scene::number(v));
                }
            }
        }
        if let Some(m) = arg("--play") {
            a.play_map = m;
            tasks.push(a.update(Msg::Play));
        }
        if let Some(p) = arg("--shot") {
            a.shot = Some((p.into(), Instant::now() + Duration::from_secs(3)));
        }
        (a, Task::batch(tasks))
    }

    fn subscription(&self) -> Subscription<Msg> {
        Subscription::batch([
            iced::time::every(Duration::from_millis(300)).map(|_| Msg::Tick),
            keyboard::listen().map(Msg::Key),
            iced::window::close_requests().map(|_| Msg::Close),
        ])
    }

    pub fn style_doc(&self) -> Option<&StyleDoc> {
        let m = self.open.as_ref()?;
        match self.tab {
            Tab::Hud => Some(&m.hud),
            Tab::Menu => Some(&m.menu),
            _ => None,
        }
    }

    fn style_mut(&mut self) -> Option<&mut StyleDoc> {
        let m = self.open.as_mut()?;
        match self.tab {
            Tab::Hud => Some(&mut m.hud),
            Tab::Menu => Some(&mut m.menu),
            _ => None,
        }
    }

    fn style_id(&self) -> DocId {
        if self.tab == Tab::Menu { DocId::Menu } else { DocId::Hud }
    }

    /// Call before every change. Changes of the same thing within a second are one step
    fn remember(&mut self, id: DocId, what: &str) {
        let now = Instant::now();
        let same = self.last_edit.as_ref().is_some_and(|(i, w, t)| *i == id && w == what && now - *t < Duration::from_secs(1));
        self.last_edit = Some((id, what.to_string(), now));
        self.last_change = Some(now);
        let Some(m) = &mut self.open else { return };
        if !same {
            let text = m.text(id);
            m.undo.push((id, text));
            if m.undo.len() > 300 {
                m.undo.remove(0);
            }
        }
        m.redo.clear();
        m.place(id).dirty = true;
    }

    fn load(&mut self, name: String) -> Task<Msg> {
        let Some(g) = &self.game else { return Task::none() };
        let roots = g.roots(&name);
        let hud = StyleDoc::load(&roots, true, project::chosen(&roots[0], "huds"));
        let menu = StyleDoc::load(&roots, false, project::chosen(&roots[0], "menus"));
        let mut assets = Assets::new(roots.clone());
        assets.fonts = Some(self.fonts.clone());
        let m = Mod {
            hud,
            menu,
            picture: LineDoc::load(&roots, "picture.txt"),
            fog: LineDoc::load(&roots, "fog.lst"),
            skill: LineDoc::load(&roots, "skill.cfg"),
            gam: LineDoc::load(&roots[..1], "liblist.gam"),
            maps: project::names(&roots, "maps", "bsp"),
            undo: vec![],
            redo: vec![],
            assets,
            name,
            roots,
        };
        self.test.game = m.gam.lines.get("game").unwrap_or("Half-Life").to_string();
        self.map = "default".into();
        self.status = (format!("Opened {}", m.name), false);
        self.open = Some(m);
        self.last_edit = None;
        self.load_fonts()
    }

    /// Font files of the styles
    fn load_fonts(&mut self) -> Task<Msg> {
        let Some(m) = &mut self.open else { return Task::none() };
        let mut tasks = vec![];
        let files: Vec<String> = [&m.hud, &m.menu]
            .iter()
            .flat_map(|d| d.all())
            .filter(|n| n.is("font"))
            .filter_map(|n| n.get("file").map(str::to_string))
            .filter(|f| !self.font_files.contains_key(f))
            .collect();
        for f in files {
            let Some(path) = m.assets.find(&f) else { continue };
            // nobody else may hold the fonts while one is added
            m.assets.fonts = None;
            if let Some(fonts) = Rc::get_mut(&mut self.fonts)
                && let Some((family, data)) = fonts.add_file(&path)
            {
                self.font_files.insert(f, family);
                if let Some(data) = data {
                    tasks.push(iced::font::load(data).discard());
                }
            }
        }
        m.assets.fonts = Some(self.fonts.clone());
        Task::batch(tasks)
    }

    fn save(&mut self) -> bool {
        self.last_change = None;
        let Some(m) = &mut self.open else { return true };
        let mut saved = vec![];
        for id in [DocId::Hud, DocId::Menu, DocId::Picture, DocId::Fog, DocId::Skill, DocId::Gam] {
            if !m.place(id).dirty {
                continue;
            }
            let r = match id {
                DocId::Hud => m.hud.save(),
                DocId::Menu => m.menu.save(),
                DocId::Picture => m.picture.save(),
                DocId::Fog => m.fog.save(),
                DocId::Skill => m.skill.save(),
                DocId::Gam => m.gam.save(),
            };
            if let Err(e) = r {
                self.status = (e, true);
                return false;
            }
            saved.push(m.place(id).path.file_name().unwrap_or_default().to_string_lossy().into_owned());
        }
        if !saved.is_empty() {
            self.status = (format!("Saved {}", saved.join(", ")), false);
        }
        true
    }

    fn write_choice(&mut self, name: Option<&str>) {
        let tab = self.tab;
        let Some(m) = &self.open else { return };
        let path = m.roots[0].join(folder(tab == Tab::Hud)).join("default.lst");
        if let Err(e) = project::write(&path, &format!("{}\n", name.unwrap_or("classic"))) {
            self.status = (format!("The choice couldn't be saved: {e}"), true);
        }
    }

    fn back(&mut self, redo: bool) {
        let Some(m) = &mut self.open else { return };
        let Some((id, text)) = (if redo { m.redo.pop() } else { m.undo.pop() }) else {
            self.status = (format!("Nothing to {}", if redo { "redo" } else { "undo" }), false);
            return;
        };
        let now = m.text(id);
        if redo { m.undo.push((id, now)) } else { m.redo.push((id, now)) }
        let roots = m.roots.clone();
        match id {
            DocId::Hud => m.hud.set_text(&text, &roots),
            DocId::Menu => m.menu.set_text(&text, &roots),
            DocId::Picture => m.picture.lines = lines::Lines::parse(&text),
            DocId::Fog => m.fog.lines = lines::Lines::parse(&text),
            DocId::Skill => m.skill.lines = lines::Lines::parse(&text),
            DocId::Gam => m.gam.lines = lines::Lines::parse(&text),
        }
        m.place(id).dirty = true;
        self.last_edit = None;
        self.last_change = Some(Instant::now());
        self.tab = match id {
            DocId::Hud => Tab::Hud,
            DocId::Menu => Tab::Menu,
            DocId::Picture | DocId::Fog => Tab::Picture,
            DocId::Skill => Tab::Balance,
            DocId::Gam => Tab::Mod,
        };
    }

    /// Changes the selected block
    fn change(&mut self, what: &str, f: impl FnOnce(&mut style::Block)) -> Task<Msg> {
        let Some(path) = self.style_doc().filter(|d| d.name.is_some()).map(|d| d.own().cloned().unwrap_or_default()) else { return Task::none() };
        if self.style_doc().is_some_and(|d| d.as_text || matches!(d.selected, Some(Target::Base(_)))) {
            return Task::none();
        }
        self.remember(self.style_id(), &format!("{path:?} {what}"));
        if let Some(b) = self.style_mut().and_then(|d| d.root.block_mut(&path)) {
            f(b);
        }
        self.after_change()
    }

    fn after_change(&mut self) -> Task<Msg> {
        let roots = self.open.as_ref().map(|m| m.roots.clone()).unwrap_or_default();
        if let Some(d) = self.style_mut() {
            d.update_bases(&roots);
        }
        self.load_fonts()
    }

    fn add_node(&mut self, parent: style::Path, n: style::Node) -> Task<Msg> {
        self.remember(self.style_id(), "add");
        self.last_edit = None;
        if let Some(d) = self.style_mut()
            && let Some(p) = d.add(&parent, n)
        {
            d.selected = Some(Target::Own(p));
        }
        self.after_change()
    }

    fn drag(&mut self, dx: f32, dy: f32, resize: bool) -> Task<Msg> {
        let scale = self.size.1 as f32 / 768.;
        let Some(g) = &self.grab else { return Task::none() };
        let (path, hit, start) = (g.path.clone(), g.hit.clone(), g.start.clone());
        let Some(n) = self.style_doc().and_then(|d| d.root.at(&path)) else { return Task::none() };
        let anchor = scene::Anchor::parse(n.get("anchor").unwrap_or(match n.key.as_str() {
            "weapons" => "top",
            "pickups" => "right",
            "damage" => "left",
            _ => "left top",
        }));
        let known = schema::settings(self.tab == Tab::Hud, &n.key);
        let has = |k: &str| known.iter().any(|s| s.key == k);
        if !(has("x") || n.is("button")) || n.is("button") {
            return Task::none();
        }
        let moved = |old: &str, d: f32, side: f32| {
            if old.trim().ends_with('%') {
                format!("{}%", ((scene::number(old) + d / side * 100.) * 10.).round() / 10.)
            } else {
                format!("{}", (scene::number(old) + d / scale).round())
            }
        };
        if resize {
            if !has("width") && !has("height") {
                return Task::none();
            }
            // a size that isn't written starts from what is seen
            let old = |s: &str, now: f32| if scene::number(s) == 0. { format!("{}", now / scale) } else { s.to_string() };
            let (sx, sy) = (if anchor.right { -1. } else if anchor.left { 1. } else { 2. }, if anchor.bottom { -1. } else if anchor.top { 1. } else { 2. });
            let w = moved(&old(&start[2], hit.r.w), dx * f32::abs(sx), hit.parent.w);
            let h = moved(&old(&start[3], hit.r.h), dy * f32::abs(sy), hit.parent.h);
            let keep = |s: String| if scene::number(&s) < 1. { "1".to_string() } else { s };
            let wide = has("width");
            return self.change("size", |b| {
                if wide {
                    b.set("width", &keep(w));
                }
                b.set("height", &keep(h));
            });
        }
        let x = moved(&start[0], if anchor.right { -dx } else { dx }, hit.parent.w);
        let y = moved(&start[1], if anchor.bottom { -dy } else { dy }, hit.parent.h);
        self.change("place", |b| {
            b.set("x", &x);
            b.set("y", &y);
        })
    }

    fn nudge(&mut self, dx: f32, dy: f32) -> Task<Msg> {
        let scale = self.size.1 as f32 / 768.;
        let scene = self.scene();
        let hit = self.style_doc().and_then(|d| d.selected.clone()).and_then(|t| scene.hits.iter().rev().find(|h| h.target == t).cloned());
        let Some(hit) = hit else { return Task::none() };
        self.start_grab(hit);
        let t = self.drag(dx * scale, dy * scale, false);
        self.grab = None;
        t
    }

    fn start_grab(&mut self, hit: Hit) {
        self.grab = None;
        if let Target::Own(p) = &hit.target
            && let Some(n) = self.style_doc().and_then(|d| d.root.at(p))
        {
            let default = |k: &str| match (n.key.as_str(), k) {
                ("weapons", "y") => "24",
                ("pickups" | "damage", "x") => "30",
                _ => "0",
            };
            let start = ["x", "y", "width", "height"].map(|k| n.get(k).unwrap_or(default(k)).to_string());
            self.grab = Some(Grab { path: p.clone(), hit, start });
        }
    }

    pub fn scene(&self) -> scene::Scene {
        let (Some(m), Some(d)) = (&self.open, self.style_doc()) else { return scene::Scene::default() };
        let input = scene::Input {
            bases: &d.bases,
            root: &d.root,
            assets: &m.assets,
            fonts: &self.fonts,
            font_files: &self.font_files,
            test: &self.test,
            size: (self.size.0 as f32, self.size.1 as f32),
            focus: d.own().map(|p| p.as_slice()),
        };
        if d.hud { scene::hud(&input) } else { scene::menu(&input) }
    }

    /// Copies a picture into the mod when it isn't there yet, and gives its name for the file
    fn bring_picture(&self, file: &Path) -> Result<String, String> {
        let m = self.open.as_ref().ok_or("No mod is open")?;
        let d = self.style_doc().ok_or("No style is open")?;
        let inside = m.roots.iter().find_map(|r| file.strip_prefix(r).ok()).map(Path::to_path_buf);
        let path = match inside {
            Some(p) => p,
            None => {
                let name = file.file_name().ok_or("This is not a file")?.to_string_lossy().replace(' ', "_").to_lowercase();
                let to = Path::new(folder(d.hud)).join(d.name.as_deref().unwrap_or("pictures")).join(name);
                let target = m.roots[0].join(&to);
                std::fs::create_dir_all(target.parent().unwrap()).map_err(|e| e.to_string())?;
                if target.exists() && std::fs::read(&target).ok() != std::fs::read(file).ok() {
                    return Err(format!("There is already another picture at {}", to.display()));
                }
                std::fs::copy(file, &target).map_err(|e| format!("The picture couldn't be copied: {e}"))?;
                to
            }
        };
        Ok(path.with_extension("").to_string_lossy().replace('\\', "/"))
    }

    pub fn update(&mut self, msg: Msg) -> Task<Msg> {
        match msg {
            Msg::Tab(t) => {
                self.tab = t;
                self.open_color = None;
            }
            Msg::OpenMod(name) => {
                if self.save() {
                    return self.load(name);
                }
            }
            Msg::NewFolder(s) => self.new_folder = s,
            Msg::NewTitle(s) => self.new_title = s,
            Msg::Create => {
                if !self.save() {
                    return Task::none();
                }
                let Some(g) = &self.game else { return Task::none() };
                let name = self.new_folder.trim().to_string();
                if let Err(e) = g.create(&name, &self.new_title) {
                    self.status = (e, true);
                    return Task::none();
                }
                // its own HUD and menu to start with
                let roots = g.roots(&name);
                for f in ["huds", "menus"] {
                    if let Some(t) = roots.iter().find_map(|r| project::read(&r.join(f).join("hl2.txt"))) {
                        let t = t.replace("title \"Half-Life 2 style\"", &format!("title \"{name}\""));
                        let _ = project::write(&roots[0].join(f).join(format!("{name}.txt")), &t);
                        let _ = project::write(&roots[0].join(f).join("default.lst"), &format!("{name}\n"));
                    }
                }
                self.new_folder.clear();
                self.new_title.clear();
                let t = self.load(name.clone());
                self.status = (format!("Made the mod {name}, with its own HUD and menu"), false);
                return t;
            }
            Msg::Play => {
                if self.running.as_mut().is_some_and(|c| matches!(c.try_wait(), Ok(None))) {
                    self.status = ("The game is running already. It follows what you change".into(), false);
                    return Task::none();
                }
                if !self.save() {
                    return Task::none();
                }
                let (Some(g), Some(m)) = (&self.game, &self.open) else { return Task::none() };
                let renderer = match self.renderer {
                    Renderer::Vulkan => "vk",
                    Renderer::OpenGl => "gl",
                    Renderer::Software => "soft",
                };
                match g.play(&m.name, &self.play_map, self.windowed, renderer) {
                    Ok(c) => {
                        self.running = Some(c);
                        self.status = ("The game is starting. It follows everything you save here".into(), false);
                    }
                    Err(e) => self.status = (format!("The game couldn't be started: {e}"), true),
                }
            }
            Msg::PlayMap(s) => self.play_map = if s == view::NO_MAP { String::new() } else { s },
            Msg::PlayRenderer(r) => self.renderer = r,
            Msg::Windowed(w) => self.windowed = w,
            Msg::OpenFolder => {
                if let Some(m) = &self.open {
                    let _ = std::process::Command::new("explorer").arg(&m.roots[0]).spawn();
                }
            }
            Msg::Save => {
                if self.save() && !self.status.0.starts_with("Saved") {
                    self.status = ("Everything is saved".into(), false);
                }
            }
            Msg::AutoSave(a) => self.auto_save = a,
            Msg::Undo => {
                self.back(false);
                return self.load_fonts();
            }
            Msg::Redo => {
                self.back(true);
                return self.load_fonts();
            }
            Msg::Tick => return self.tick(),
            Msg::Close => {
                if !self.save() {
                    let keep = rfd::MessageDialog::new()
                        .set_title("Eyetek Devkit")
                        .set_description(format!("{}\n\nClose without saving?", self.status.0))
                        .set_buttons(rfd::MessageButtons::YesNo)
                        .show();
                    if keep != rfd::MessageDialogResult::Yes {
                        return Task::none();
                    }
                }
                return iced::exit();
            }
            Msg::Key(e) => return self.key(e),
            Msg::Choose(name) => {
                if !self.save() {
                    return Task::none();
                }
                self.write_choice(name.as_deref());
                let hud = self.tab == Tab::Hud;
                let Some(m) = &mut self.open else { return Task::none() };
                let d = StyleDoc::load(&m.roots, hud, name);
                let id = if hud { DocId::Hud } else { DocId::Menu };
                m.undo.retain(|u| u.0 != id);
                m.redo.retain(|u| u.0 != id);
                if hud { m.hud = d } else { m.menu = d }
                return self.load_fonts();
            }
            Msg::NewStyleName(s) => self.new_style = s,
            Msg::NewStyleFrom(s) => self.new_style_from = s,
            Msg::NewStyle => {
                let name = self.new_style.trim().to_string();
                let Some(m) = &self.open else { return Task::none() };
                let f = folder(self.tab == Tab::Hud);
                let to = m.roots[0].join(f).join(format!("{name}.txt"));
                if name.is_empty() || name.eq_ignore_ascii_case("classic") || !name.chars().all(|c| c.is_ascii_alphanumeric() || c == '_' || c == '-') {
                    self.status = ("The name can only have letters, digits, _ and -".into(), true);
                    return Task::none();
                }
                if to.exists() {
                    self.status = (format!("There is already one called {name}"), true);
                    return Task::none();
                }
                let from = format!("{f}/{}.txt", self.new_style_from);
                let text = m.roots.iter().find_map(|r| project::read(&r.join(&from))).unwrap_or_default();
                if let Err(e) = project::write(&to, &text) {
                    self.status = (format!("It couldn't be made: {e}"), true);
                    return Task::none();
                }
                self.new_style.clear();
                return self.update(Msg::Choose(Some(name)));
            }
            Msg::Select(t) => {
                self.open_color = None;
                if let Some(d) = self.style_mut() {
                    d.selected = t;
                }
            }
            Msg::Grab(t, hit) => {
                if self.style_doc().is_some_and(|d| d.selected != t) {
                    self.open_color = None;
                }
                if let Some(d) = self.style_mut() {
                    d.selected = t;
                }
                self.last_edit = None;
                match hit {
                    Some(h) => self.start_grab(h),
                    None => self.grab = None,
                }
            }
            Msg::Drag { dx, dy, resize } => return self.drag(dx, dy, resize),
            Msg::Drop => {
                self.grab = None;
                self.last_edit = None;
            }
            Msg::Set(key, v) => return self.change(key, |b| b.set(key, &v)),
            Msg::SetAt(i, v) => {
                return self.change(&format!("at {i}"), |b| {
                    if let Some(n) = b.nodes.get_mut(i) {
                        n.quoted |= v.contains(|c: char| !(c.is_ascii_alphanumeric() || matches!(c, '.' | '-' | '%' | '_')));
                        n.value = Some(v);
                    }
                });
            }
            Msg::SetKeyAt(i, v) => {
                return self.change(&format!("key {i}"), |b| {
                    if let Some(n) = b.nodes.get_mut(i) {
                        n.key = v;
                    }
                });
            }
            Msg::RemoveAt(i) => {
                return self.change("remove", |b| {
                    if i < b.nodes.len() {
                        b.nodes.remove(i);
                    }
                });
            }
            Msg::AddRow(key) => {
                let hud = self.tab == Tab::Hud;
                let block = self.style_doc().and_then(|d| Some(d.root.at(d.own()?)?.key.clone())).unwrap_or_default();
                let value = match schema::free_kind(&block) {
                    Some(schema::Kind::Color) => "255 255 255".to_string(),
                    Some(_) => "New name".into(),
                    None => {
                        let fonts = self.style_doc().map(|d| d.fonts()).unwrap_or_default();
                        let s = schema::settings(hud, &block).into_iter().find(|s| s.key == key);
                        match s {
                            Some(s) if s.kind == schema::Kind::Font => fonts.first().cloned().unwrap_or_default(),
                            Some(s) if s.default == "none" => "255 255 255".into(),
                            Some(s) if matches!(s.kind, schema::Kind::One(_)) && s.default.is_empty() => "options".into(),
                            Some(s) => s.default.to_string(),
                            None => String::new(),
                        }
                    }
                };
                return self.change("row", |b| {
                    let at = b.nodes.iter().rposition(|n| n.block.is_none()).map_or(0, |i| i + 1);
                    let mut n = style::Node { key, ..Default::default() };
                    n.quoted = value.contains(' ') || value.is_empty();
                    n.value = Some(value);
                    b.nodes.insert(at, n);
                });
            }
            Msg::Rename(v) => {
                let Some(path) = self.style_doc().and_then(|d| d.own().cloned()) else { return Task::none() };
                self.remember(self.style_id(), &format!("{path:?} name"));
                let is_font = self.style_mut().and_then(|d| d.root.at_mut(&path)).map(|n| {
                    let old = n.text().to_string();
                    n.value = Some(v.clone());
                    n.quoted = true;
                    n.is("font").then_some(old)
                });
                // everything that uses a font follows its name
                if let (Some(Some(old)), Some(d)) = (is_font, self.style_mut()) {
                    fn rename(b: &mut style::Block, old: &str, new: &str) {
                        for n in &mut b.nodes {
                            let uses = ["font", "focus_font", "number_font", "name_font"].iter().any(|k| n.is(k));
                            if n.block.is_none() && uses && n.text().eq_ignore_ascii_case(old) {
                                n.value = Some(new.to_string());
                                n.quoted = true;
                            }
                            if let Some(b) = &mut n.block {
                                rename(b, old, new);
                            }
                        }
                    }
                    if !old.is_empty() {
                        rename(&mut d.root, &old, &v);
                    }
                }
                return self.after_change();
            }
            Msg::Add(template) => {
                let Some(d) = self.style_doc().filter(|d| d.name.is_some()) else { return Task::none() };
                let n = style::node(template);
                // into the selected block if it can be there, else into the file
                let fits = |p: &style::Path| {
                    let key = if p.is_empty() { String::new() } else { d.root.at(p).map_or(String::new(), |n| n.key.clone()) };
                    schema::addable(d.hud, &key).iter().any(|a| a.1 == template)
                };
                let mut parent = d.own().cloned().unwrap_or_default();
                while !fits(&parent) && !parent.is_empty() {
                    parent.pop();
                }
                return self.add_node(parent, n);
            }
            Msg::CopyBase(i) => {
                if let Some(n) = self.style_doc().and_then(|d| d.bases.get(i).cloned()) {
                    return self.add_node(vec![], n);
                }
            }
            Msg::Delete => {
                if let Some(p) = self.style_doc().and_then(|d| d.own().cloned()) {
                    self.remember(self.style_id(), "delete");
                    self.last_edit = None;
                    self.style_mut().unwrap().remove(&p);
                    self.status = ("Removed. Ctrl+Z brings it back".into(), false);
                    return self.after_change();
                }
            }
            Msg::Duplicate => {
                let found = self.style_doc().and_then(|d| {
                    let p = d.own()?;
                    Some((p[..p.len() - 1].to_vec(), d.root.at(p)?.clone()))
                });
                if let Some((parent, mut n)) = found {
                    if parent.is_empty() && !n.text().is_empty() {
                        let base = n.text().to_string();
                        let taken: Vec<String> = self.style_doc().map(|d| d.all().iter().map(|n| n.text().to_lowercase()).collect()).unwrap_or_default();
                        let free = (2..).map(|i| format!("{base} {i}")).find(|s| !taken.contains(&s.to_lowercase()));
                        n.value = free;
                        n.quoted = true;
                    }
                    return self.add_node(parent, n);
                }
            }
            Msg::Shift(up) => {
                if let Some(p) = self.style_doc().and_then(|d| d.own().cloned()) {
                    self.remember(self.style_id(), "shift");
                    self.last_edit = None;
                    let d = self.style_mut().unwrap();
                    if let Some(p) = d.shift(&p, up) {
                        d.selected = Some(Target::Own(p));
                    }
                }
            }
            Msg::AsText(on) => {
                if let Some(d) = self.style_mut() {
                    if on {
                        d.editor = text_editor::Content::with_text(&style::write(&d.root));
                        d.as_text = true;
                    } else if d.error.is_none() {
                        d.as_text = false;
                    } else {
                        self.status = ("Fix the error in the text first".into(), true);
                    }
                }
            }
            Msg::Edit(a) => {
                let edit = a.is_edit();
                if edit {
                    self.remember(self.style_id(), "text");
                }
                let roots = self.open.as_ref().map(|m| m.roots.clone()).unwrap_or_default();
                if let Some(d) = self.style_mut() {
                    d.editor.perform(a);
                    if edit {
                        let t = d.editor.text();
                        d.parse(&t, &roots);
                    }
                }
                if edit {
                    return self.load_fonts();
                }
            }
            Msg::OpenColor(k) => self.open_color = if self.open_color == k { None } else { k },
            Msg::PickPicture(key, at) => {
                let start = self.open.as_ref().map(|m| m.roots[0].clone()).unwrap_or_default();
                let file = rfd::FileDialog::new().set_directory(start).add_filter("Pictures", &["png", "tga", "bmp", "dds"]).pick_file();
                if let Some(f) = file {
                    match self.bring_picture(&f) {
                        Ok(p) => {
                            // the new picture may have been looked for before
                            if let Some(m) = &mut self.open {
                                let mut a = Assets::new(m.roots.clone());
                                a.fonts = Some(self.fonts.clone());
                                m.assets = a;
                            }
                            return self.update(match at {
                                Some(i) => Msg::SetAt(i, p),
                                None => Msg::Set(key, p),
                            });
                        }
                        Err(e) => self.status = (e, true),
                    }
                }
            }
            Msg::TestValue(k, v) => {
                self.test.values.insert(k, v);
                if k == "multiplayer" {
                    self.test.values.insert("singleplayer", 1. - v);
                }
            }
            Msg::TestWeapon(i) => self.test.set_weapon(i),
            Msg::TestPage(p) => self.test.page = if p == view::FIRST_PAGE { String::new() } else { p },
            Msg::TestGame(b) => self.test.in_game = b,
            Msg::TestMulti(b) => self.test.multiplayer = b,
            Msg::ScreenSize(s) => self.size = s,
            Msg::Bright(b) => self.bright = b,
            Msg::Names(b) => self.names = b,
            Msg::Map(m) => self.map = m,
            Msg::AddMap(m) => self.map = m,
            Msg::RemoveMap => {
                if self.map != "default" {
                    self.remember(DocId::Picture, "remove map");
                    let map = self.map.clone();
                    if let Some(m) = &mut self.open {
                        m.picture.lines.remove_section(&map);
                    }
                    self.map = "default".into();
                }
            }
            Msg::Look(key, v) => {
                self.remember(DocId::Picture, key);
                let map = self.map.clone();
                if let Some(m) = &mut self.open {
                    m.picture.lines.set_in(&map, key, v.as_deref());
                }
            }
            Msg::Fog(v) => {
                self.remember(DocId::Fog, "fog");
                let map = self.map.clone();
                if let Some(m) = &mut self.open {
                    m.fog.lines.set(&map, v.as_deref());
                }
            }
            Msg::PickPhoto => {
                let start = self.open.as_ref().map(|m| m.roots[0].clone()).unwrap_or_default();
                if let Some(f) = rfd::FileDialog::new().set_directory(start).add_filter("Pictures", &["png", "tga", "bmp", "jpg"]).pick_file() {
                    match grade::Photo::open(&f) {
                        Some(p) => self.photo = p,
                        None => self.status = ("This picture couldn't be opened".into(), true),
                    }
                }
            }
            Msg::Filter(s) => self.filter = s,
            Msg::Skill(k, v) => {
                let clean: String = v.chars().filter(|c| c.is_ascii_digit() || *c == '.').collect();
                self.remember(DocId::Skill, &k);
                if let Some(m) = &mut self.open {
                    m.skill.lines.set(&k, Some(&format!("\"{clean}\"")));
                }
            }
            Msg::Gam(k, v) => {
                self.remember(DocId::Gam, k);
                let v = v.replace('"', "'");
                if let Some(m) = &mut self.open {
                    m.gam.lines.set(k, (!v.is_empty()).then(|| format!("\"{v}\"")).as_deref());
                }
                if k == "game" {
                    self.test.game = v;
                }
            }
            Msg::TakeShot => return iced::window::latest().and_then(iced::window::screenshot).map(Msg::Shot),
            Msg::Shot(s) => {
                if let Some((p, _)) = self.shot.take() {
                    let _ = image::save_buffer(p, &s.rgba, s.size.width, s.size.height, image::ColorType::Rgba8);
                }
                return iced::exit();
            }
        }
        Task::none()
    }

    fn tick(&mut self) -> Task<Msg> {
        if let Some(c) = &mut self.running
            && !matches!(c.try_wait(), Ok(None))
        {
            self.running = None;
            self.status = ("The game was closed".into(), false);
        }
        let bad = self.style_doc().is_some_and(|d| d.error.is_some());
        if self.auto_save && !bad && self.grab.is_none() && self.last_change.is_some_and(|t| t.elapsed() > Duration::from_millis(400)) {
            self.save();
        }
        if let Some((_, at)) = &self.shot
            && Instant::now() > *at
        {
            return Task::done(Msg::TakeShot);
        }

        // somebody works on the same file with another program
        let Some(m) = &mut self.open else { return Task::none() };
        let mut news = vec![];
        for hud in [true, false] {
            let d = if hud { &m.hud } else { &m.menu };
            if d.name.is_some() && d.place.changed() {
                news.push(d.name.clone().unwrap_or_default());
                let (selected, as_text) = (d.selected.clone(), d.as_text);
                let mut n = StyleDoc::load(&m.roots, hud, d.name.clone());
                n.as_text |= as_text;
                n.selected = selected.filter(|t| matches!(t, Target::Own(p) if n.root.at(p).is_some_and(|n| n.block.is_some())));
                if hud { m.hud = n } else { m.menu = n }
            }
        }
        for (d, name) in [(&mut m.picture, "picture.txt"), (&mut m.fog, "fog.lst"), (&mut m.skill, "skill.cfg"), (&mut m.gam, "liblist.gam")] {
            if d.place.changed() {
                *d = LineDoc::load(&m.roots, name);
                news.push(name.into());
            }
        }
        if !news.is_empty() {
            self.status = (format!("Loaded {} again, it was changed by another program", news.join(", ")), false);
            return self.load_fonts();
        }
        Task::none()
    }

    fn key(&mut self, e: keyboard::Event) -> Task<Msg> {
        use keyboard::key::{Key, Named};
        let keyboard::Event::KeyPressed { key, modifiers, .. } = e else { return Task::none() };
        if modifiers.command() {
            return match key.as_ref() {
                Key::Character("s") => self.update(Msg::Save),
                Key::Character("z") if modifiers.shift() => self.update(Msg::Redo),
                Key::Character("z") => self.update(Msg::Undo),
                Key::Character("y") => self.update(Msg::Redo),
                Key::Character("d") => self.update(Msg::Duplicate),
                _ => Task::none(),
            };
        }
        // with Alt, so that text fields keep their arrows
        let step = if modifiers.shift() { 10. } else { 1. };
        match key {
            Key::Named(Named::F5) => self.update(Msg::Play),
            Key::Named(Named::ArrowLeft) if modifiers.alt() => self.nudge(-step, 0.),
            Key::Named(Named::ArrowRight) if modifiers.alt() => self.nudge(step, 0.),
            Key::Named(Named::ArrowUp) if modifiers.alt() => self.nudge(0., -step),
            Key::Named(Named::ArrowDown) if modifiers.alt() => self.nudge(0., step),
            _ => Task::none(),
        }
    }
}

impl Mod {
    fn text(&self, id: DocId) -> String {
        match id {
            DocId::Hud => self.hud.text(),
            DocId::Menu => self.menu.text(),
            DocId::Picture => self.picture.lines.text(),
            DocId::Fog => self.fog.lines.text(),
            DocId::Skill => self.skill.lines.text(),
            DocId::Gam => self.gam.lines.text(),
        }
    }

    fn place(&mut self, id: DocId) -> &mut docs::Place {
        match id {
            DocId::Hud => &mut self.hud.place,
            DocId::Menu => &mut self.menu.place,
            DocId::Picture => &mut self.picture.place,
            DocId::Fog => &mut self.fog.place,
            DocId::Skill => &mut self.skill.place,
            DocId::Gam => &mut self.gam.place,
        }
    }

    pub fn can(&self, redo: bool) -> bool {
        !(if redo { &self.redo } else { &self.undo }).is_empty()
    }

    pub fn dirty(&self) -> bool {
        self.hud.place.dirty || self.menu.place.dirty || self.picture.place.dirty || self.fog.place.dirty || self.skill.place.dirty || self.gam.place.dirty
    }
}


#[cfg(test)]
mod tests {
    use super::*;

    /// A game folder with one mod
    fn app(name: &str) -> (App, PathBuf) {
        let dir = std::env::temp_dir().join(format!("eyetek-devkit-{name}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        let w = |f: &str, t: &str| project::write(&dir.join(f), t).unwrap();
        w("xash3d.exe", "");
        w("valve/skill.cfg", "// numbers\nsk_headcrab_health1\t\"10\"\n");
        w("valve/fog.lst", "// fog\ndefault 1\n");
        w("valve/liblist.gam", "game \"Half-Life\"\n");
        w("valve/huds/hl2.txt", "title \"Half-Life 2 style\"\ngroup \"health\" { anchor \"left bottom\" x 16 y 20 width 100 height 60\n\tbox { width 100% height 100% color \"0 0 0 80\" }\n}\n");
        w("valve/menus/hl2.txt", "title \"Half-Life 2 style\"\ntext \"t\" { text \"%game%\" x 10% y 30 }\n");
        let mut a = App::new(Some(Game::at(dir.clone())));
        a.auto_save = false;
        a.new_folder = "mymod".into();
        let _ = a.update(Msg::Create);
        assert!(!a.status.1, "{}", a.status.0);
        (a, dir)
    }

    fn file(d: &Path, f: &str) -> String {
        project::read(&d.join(f)).unwrap_or_default()
    }

    #[test]
    fn drag_undo_save() {
        let (mut a, dir) = app("drag");
        a.tab = Tab::Hud;
        let t = Target::Own(vec![1]);
        let hit = a.scene().hits.into_iter().find(|h| h.target == t).unwrap();
        let _ = a.update(Msg::Grab(Some(t), Some(hit)));
        let scale = a.size.1 as f32 / 768.;
        // more than one step of the mouse is still one step of undo
        for i in 1..=10 {
            let _ = a.update(Msg::Drag { dx: i as f32 * scale, dy: -(i as f32) * scale, resize: false });
        }
        let _ = a.update(Msg::Drop);
        let n = &a.open.as_ref().unwrap().hud.root.nodes[1];
        assert_eq!((n.get("x"), n.get("y")), (Some("26"), Some("30")));
        assert!(!file(&dir, "mymod/huds/mymod.txt").contains("26"));
        let _ = a.update(Msg::Save);
        assert!(file(&dir, "mymod/huds/mymod.txt").contains("x 26"));
        let _ = a.update(Msg::Undo);
        let _ = a.update(Msg::Save);
        assert!(file(&dir, "mymod/huds/mymod.txt").contains("x 16"));
        assert!(!a.open.as_ref().unwrap().can(false));
        let _ = a.update(Msg::Redo);
        assert_eq!(a.open.as_ref().unwrap().hud.root.nodes[1].get("x"), Some("26"));
        std::fs::remove_dir_all(dir).unwrap();
    }

    #[test]
    fn percent_stays() {
        let (mut a, dir) = app("percent");
        a.tab = Tab::Menu;
        let t = Target::Own(vec![1]);
        let _ = a.update(Msg::Select(Some(t.clone())));
        let hit = a.scene().hits.into_iter().find(|h| h.target == t).unwrap();
        let width = hit.parent.w;
        let _ = a.update(Msg::Grab(Some(t), Some(hit)));
        let _ = a.update(Msg::Drag { dx: width / 10., dy: 0., resize: false });
        assert_eq!(a.open.as_ref().unwrap().menu.root.nodes[1].get("x"), Some("20%"));
        std::fs::remove_dir_all(dir).unwrap();
    }

    /// What comes from valve is only written into the mod, and only when it was changed
    #[test]
    fn valve_is_never_touched() {
        let (mut a, dir) = app("valve");
        let _ = a.update(Msg::Skill("sk_headcrab_health1".into(), "25".into()));
        let _ = a.update(Msg::Look("contrast", Some("1.2".into())));
        let _ = a.update(Msg::Save);
        assert_eq!(file(&dir, "valve/skill.cfg"), "// numbers\nsk_headcrab_health1\t\"10\"\n");
        assert!(file(&dir, "mymod/skill.cfg").contains("\"25\"") && file(&dir, "mymod/skill.cfg").contains("// numbers"));
        assert!(file(&dir, "mymod/picture.txt").contains("contrast 1.2"));
        assert!(!dir.join("mymod/fog.lst").exists());
        // for one map only
        let _ = a.update(Msg::AddMap("c1a0".into()));
        let _ = a.update(Msg::Fog(Some("1 10 20 30 5".into())));
        let _ = a.update(Msg::Look("contrast", Some("0.8".into())));
        let _ = a.update(Msg::Save);
        assert!(file(&dir, "mymod/fog.lst").contains("c1a0 1 10 20 30 5"), "{}", file(&dir, "mymod/fog.lst"));
        let p = a.open.as_ref().unwrap();
        assert_eq!((p.picture.lines.get_in("default", "contrast"), p.picture.lines.get_in("c1a0", "contrast")), (Some("1.2"), Some("0.8")));
        std::fs::remove_dir_all(dir).unwrap();
    }

    #[test]
    fn add_change_remove() {
        let (mut a, dir) = app("add");
        a.tab = Tab::Hud;
        for (_, template) in schema::addable(true, "") {
            let _ = a.update(Msg::Add(template));
            let _ = a.update(Msg::Duplicate);
            let _ = a.scene();
            let _ = a.view();
        }
        let _ = a.update(Msg::Save);
        assert!(!a.status.1, "{}", a.status.0);
        assert!(style::parse(&file(&dir, "mymod/huds/mymod.txt")).is_ok());
        let count = a.open.as_ref().unwrap().hud.root.nodes.len();
        let _ = a.update(Msg::Delete);
        assert_eq!(a.open.as_ref().unwrap().hud.root.nodes.len(), count - 1);
        // text with an error isn't saved over the good file
        let _ = a.update(Msg::AsText(true));
        let good = file(&dir, "mymod/huds/mymod.txt");
        let _ = a.update(Msg::Edit(text_editor::Action::Edit(text_editor::Edit::Insert('{'))));
        let _ = a.update(Msg::Save);
        assert!(a.status.1 && file(&dir, "mymod/huds/mymod.txt") == good);
        std::fs::remove_dir_all(dir).unwrap();
    }
}

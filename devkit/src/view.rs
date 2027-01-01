//! How the window looks.

use crate::docs::{StyleDoc, folder};
use crate::preview::{Preview, color, take_backdrop};
use crate::scene::{self, Rgba, Target, VALUES, WEAPONS};
use crate::schema::{self, Kind, Setting};
use crate::{App, Mod, Msg, Renderer, SIZES, Tab, project};
use iced::widget::{
    Column, Row, Space, button, canvas, checkbox, column, container, image, pick_list, row, scrollable, slider, text, text_editor, text_input, tooltip,
};
use iced::{Alignment, Background, Border, Center, Color, Element, Fill, Font, Length, Padding, Theme, font};

type E<'a> = Element<'a, Msg>;
pub const NO_MAP: &str = "(main menu)";
pub const FIRST_PAGE: &str = "(first page)";
const CLASSIC: &str = "(Half-Life's own)";
const SMALL: f32 = 13.;
const BOLD: Font = Font { weight: font::Weight::Bold, ..Font::DEFAULT };

pub fn theme() -> Theme {
    Theme::custom(
        "Eyetek".to_string(),
        iced::theme::Palette {
            background: Color::from_rgb8(24, 27, 31),
            text: Color::from_rgb8(222, 226, 230),
            primary: Color::from_rgb8(224, 138, 40),
            success: Color::from_rgb8(92, 176, 110),
            warning: Color::from_rgb8(226, 180, 70),
            danger: Color::from_rgb8(216, 84, 72),
        },
    )
}

fn dim(t: &Theme) -> text::Style {
    text::Style { color: Some(Color { a: 0.6, ..t.palette().text }) }
}

fn panel(_: &Theme) -> container::Style {
    container::Style { background: Some(Background::Color(Color::from_rgb8(32, 36, 41))), ..Default::default() }
}

fn card(_: &Theme) -> container::Style {
    container::Style {
        background: Some(Background::Color(Color::from_rgb8(32, 36, 41))),
        border: Border { radius: 8.into(), ..Border::default() },
        ..Default::default()
    }
}

fn flat(selected: bool) -> impl Fn(&Theme, button::Status) -> button::Style {
    move |t, s| {
        let p = t.palette();
        let back = match (selected, s) {
            (true, _) => Color { a: 0.28, ..p.primary },
            (_, button::Status::Hovered) => Color { a: 0.07, ..Color::WHITE },
            _ => Color::TRANSPARENT,
        };
        let a = if s == button::Status::Disabled { 0.35 } else { 1. };
        button::Style { background: Some(back.into()), text_color: Color { a, ..p.text }, border: Border { radius: 5.into(), ..Border::default() }, ..Default::default() }
    }
}

fn quiet(t: &Theme, s: button::Status) -> button::Style {
    let p = t.palette();
    let back = Color { a: if s == button::Status::Hovered { 0.16 } else { 0.08 }, ..Color::WHITE };
    let a = if s == button::Status::Disabled { 0.35 } else { 1. };
    button::Style { background: Some(back.into()), text_color: Color { a, ..p.text }, border: Border { radius: 5.into(), ..Border::default() }, ..Default::default() }
}

fn title<'a>(s: impl text::IntoFragment<'a>) -> E<'a> {
    text(s).size(17).font(BOLD).into()
}

fn note<'a>(s: impl text::IntoFragment<'a>) -> E<'a> {
    text(s).size(SMALL).style(dim).into()
}

fn small<'a>(label: &'a str, m: Option<Msg>) -> E<'a> {
    button(text(label).size(SMALL)).padding([4, 9]).style(quiet).on_press_maybe(m).into()
}

fn help<'a>(what: E<'a>, tip: &'a str) -> E<'a> {
    if tip.is_empty() {
        return what;
    }
    let tip = container(text(tip).size(SMALL)).padding(8).max_width(320).style(|_| container::Style {
        background: Some(Color::from_rgb8(52, 58, 66).into()),
        border: Border { radius: 5.into(), ..Border::default() },
        ..Default::default()
    });
    tooltip(what, tip, tooltip::Position::Bottom).into()
}

/// The text of a file looks better without _
fn words(s: &str) -> String {
    let s = s.replace('_', " ");
    let mut c = s.chars();
    c.next().map_or(String::new(), |f| f.to_uppercase().collect::<String>() + c.as_str())
}

fn field<'a>(label: impl text::IntoFragment<'a>, tip: &'a str, what: E<'a>, remove: Option<Msg>) -> E<'a> {
    let label = container(text(label).size(SMALL)).width(112);
    let mut r = row![help(label.into(), tip), what].spacing(6).align_y(Center);
    if let Some(m) = remove {
        r = r.push(button(text("x").size(12)).padding([2, 6]).style(flat(false)).on_press(m));
    }
    r.into()
}

impl App {
    pub fn view(&self) -> E<'_> {
        let body: E = match (&self.open, self.tab) {
            (Some(m), Tab::Hud) => self.style_page(m, &m.hud),
            (Some(m), Tab::Menu) => self.style_page(m, &m.menu),
            (Some(m), Tab::Picture) => self.picture_page(m),
            (Some(m), Tab::Balance) => self.balance_page(m),
            _ => self.mod_page(),
        };
        let (msg, bad) = &self.status;
        let bad = *bad;
        let status = container(
            row![
                text(msg).size(SMALL).style(move |t: &Theme| if bad { text::Style { color: Some(Color::from_rgb8(255, 140, 120)) } } else { dim(t) }),
                Space::new().width(Fill),
                note(if self.open.as_ref().is_some_and(Mod::dirty) { "Not saved yet" } else { "" }),
            ]
            .spacing(10),
        )
        .padding([6, 14])
        .width(Fill)
        .style(panel);
        column![self.bar(), container(body).width(Fill).height(Fill), status].into()
    }

    fn bar(&self) -> E<'_> {
        let open = self.open.is_some();
        let tab = |t: Tab, s: &'static str| -> E {
            button(text(s).size(15)).padding([8, 16]).style(flat(self.tab == t)).on_press_maybe((open || t == Tab::Mod).then_some(Msg::Tab(t))).into()
        };
        let mut r = row![
            tab(Tab::Mod, "Mod"),
            tab(Tab::Hud, "HUD"),
            tab(Tab::Menu, "Menu"),
            tab(Tab::Picture, "Picture"),
            tab(Tab::Balance, "Damage and health"),
            Space::new().width(Fill),
        ]
        .spacing(4)
        .align_y(Center);
        if let Some(m) = &self.open {
            let maps: Vec<String> = std::iter::once(NO_MAP.to_string()).chain(m.maps.iter().cloned()).collect();
            let map = if self.play_map.is_empty() { NO_MAP.to_string() } else { self.play_map.clone() };
            r = r
                .push(small("Undo", m.can(false).then_some(Msg::Undo)))
                .push(small("Redo", m.can(true).then_some(Msg::Redo)))
                .push(small("Save", m.dirty().then_some(Msg::Save)))
                .push(Space::new().width(10))
                .push(note("Start at"))
                .push(pick_list(maps, Some(map), Msg::PlayMap).text_size(SMALL).width(150))
                .push(button(text(if self.running.is_some() { "Running" } else { "Play" }).size(15).font(BOLD)).padding([7, 20]).on_press_maybe(self.running.is_none().then_some(Msg::Play)));
        }
        container(r).padding([7, 12]).width(Fill).style(panel).into()
    }

    // ------------------------------------------------------------ Mod

    fn mod_page(&self) -> E<'_> {
        let Some(g) = &self.game else {
            return container(column![title("The game isn't here"), note("Put EyetekDevkit.exe into the folder with Eyetek.exe or xash3d.exe and start it again.")].spacing(8)).center(Fill).into();
        };
        let now = self.open.as_ref().map(|m| m.name.as_str());
        let mut list = Column::new().spacing(2);
        for name in g.mods() {
            let on = now.is_some_and(|n| n == name);
            list = list.push(button(text(name.clone()).size(15)).width(Fill).padding([7, 12]).style(flat(on)).on_press(Msg::OpenMod(name)));
        }
        list = list.push(button(text("valve (Half-Life itself)").size(15)).width(Fill).padding([7, 12]).style(flat(now == Some("valve"))).on_press(Msg::OpenMod("valve".into())));

        let make = column![
            title("New mod"),
            field("Folder", "Letters, digits, _ and -", text_input("mymod", &self.new_folder).on_input(Msg::NewFolder).on_submit(Msg::Create).size(14).into(), None),
            field("Name", "What players see", text_input("My mod", &self.new_title).on_input(Msg::NewTitle).on_submit(Msg::Create).size(14).into(), None),
            button(text("Make it").size(14)).padding([6, 16]).on_press_maybe((!self.new_folder.trim().is_empty()).then_some(Msg::Create)),
        ]
        .spacing(8);
        let left = container(column![title("Mods"), scrollable(list).height(Fill), make].spacing(12)).padding(16).width(340).height(Fill).style(panel);

        let Some(m) = &self.open else {
            let half_life = g.half_life.as_ref().map_or("Half-Life wasn't found".to_string(), |h| format!("Half-Life: {}", h.display()));
            return row![left, container(column![title("Pick a mod on the left, or make a new one"), note(half_life)].spacing(8)).center(Fill)].into();
        };
        let gam = |label: &'static str, key: &'static str, tip: &'static str| {
            field(label, tip, text_input("", m.gam.lines.get(key).unwrap_or("")).on_input(move |v| Msg::Gam(key, v)).size(14).into(), None)
        };
        let map = |label: &'static str, key: &'static str| {
            let now = m.gam.lines.get(key).map(str::to_string);
            field(label, "", pick_list(m.maps.as_slice(), now, move |v| Msg::Gam(key, v)).text_size(14).width(Fill).placeholder("none").into(), None)
        };
        let about: E = if m.name == "valve" {
            note("This is the folder of Half-Life itself. What you change here is used when no mod is running.")
        } else {
            column![
                gam("Name", "game", "What players see"),
                gam("Version", "version", ""),
                gam("Website", "url_info", ""),
                map("First map", "startmap"),
                map("Training map", "trainmap"),
                field(
                    "Players",
                    "",
                    pick_list(["singleplayer_only", "multiplayer_only"], m.gam.lines.get("type").and_then(|t| ["singleplayer_only", "multiplayer_only"].into_iter().find(|o| *o == t)), |v| Msg::Gam("type", v.into()))
                        .placeholder("both")
                        .text_size(14)
                        .width(Fill)
                        .into(),
                    None
                ),
            ]
            .spacing(8)
            .into()
        };
        let run = column![
            field("Renderer", "", pick_list([Renderer::Vulkan, Renderer::OpenGl, Renderer::Software], Some(self.renderer), Msg::PlayRenderer).text_size(14).width(Fill).into(), None),
            checkbox(self.windowed).label("In a window, so that you can see this program too").on_toggle(Msg::Windowed).text_size(14),
            checkbox(self.auto_save).label("Save every change right away").on_toggle(Msg::AutoSave).text_size(14),
            note("While the game runs, it shows every saved change of the HUD, menu, picture and fog by itself. Damage and health change with the next map."),
        ]
        .spacing(10);
        let right = column![
            row![title(m.name.clone()), Space::new().width(Fill), small("Open the folder", Some(Msg::OpenFolder))].align_y(Center),
            about,
            Space::new().height(8),
            title("Trying it"),
            run,
            Space::new().height(8),
            title("Keys"),
            note("F5 starts the game. Ctrl+S saves, Ctrl+Z and Ctrl+Y undo and redo, Ctrl+D makes a copy. Alt with the arrows moves what is selected, Shift makes it faster."),
        ]
        .spacing(12)
        .max_width(560);
        row![left, scrollable(container(right).padding(24).width(Fill)).height(Fill)].into()
    }

    // ------------------------------------------------------------ HUD and menu

    fn style_page<'a>(&'a self, m: &'a Mod, d: &'a StyleDoc) -> E<'a> {
        let what = if d.hud { "HUD" } else { "menu" };
        let names = project::names(&m.roots, folder(d.hud), "txt");
        let choices: Vec<String> = std::iter::once(CLASSIC.to_string()).chain(names.iter().cloned()).collect();
        let now = d.name.clone().unwrap_or(CLASSIC.into());
        let top = row![
            note(format!("This mod's {what}")),
            pick_list(choices, Some(now), |s| Msg::Choose((s != CLASSIC).then_some(s))).text_size(SMALL).width(160),
            Space::new().width(12),
            note("New one"),
            text_input("name", &self.new_style).on_input(Msg::NewStyleName).on_submit(Msg::NewStyle).size(SMALL).width(120),
            note("from"),
            pick_list(names, Some(self.new_style_from.clone()), Msg::NewStyleFrom).text_size(SMALL).width(120),
            small("Make it", (!self.new_style.trim().is_empty()).then_some(Msg::NewStyle)),
            Space::new().width(Fill),
            checkbox(d.as_text).label("Edit as text").on_toggle(Msg::AsText).text_size(SMALL).size(15),
        ]
        .spacing(8)
        .align_y(Center);
        let top = container(top).padding([8, 14]);

        if d.name.is_none() {
            let s = format!("This mod uses the normal {what} of Half-Life. Pick another one above, or make a new one.");
            return column![top, container(text(s)).center(Fill)].into();
        }

        let scene = self.scene();
        let mut problems = scene.problems.clone();
        if let Some(e) = &d.error {
            problems.insert(0, format!("Line {}: {}", e.line, e.message));
        }
        let (w, h) = (self.size.0 as f32, self.size.1 as f32);
        let selected = d.selected.clone();
        let view = iced::widget::responsive(move |space| {
            let k = (space.width / w).min(space.height / h);
            let (pw, ph) = (Length::Fixed(w * k), Length::Fixed(h * k));
            let mut scene = self.scene();
            let back = take_backdrop(&mut scene, &m.assets);
            let p = Preview { scene, assets: &m.assets, selected: selected.clone(), on_picture: back.is_some(), bright: self.bright, names: self.names };
            let p = canvas(p).width(pw).height(ph);
            let p: E = match back {
                Some(h) => iced::widget::stack![image(h).width(pw).height(ph).content_fit(iced::ContentFit::Fill), p].into(),
                None => p.into(),
            };
            container(p).center(Fill).into()
        });
        let mut middle = column![container(view).height(Fill).width(Fill)].spacing(8).padding(Padding { top: 0., right: 10., bottom: 10., left: 10. });
        if !problems.is_empty() {
            let list = Column::with_children(problems.iter().take(4).map(|p| text(p.clone()).size(SMALL).style(|_: &Theme| text::Style { color: Some(Color::from_rgb8(255, 140, 120)) }).into()));
            middle = middle.push(container(list).padding(8).width(Fill).style(card));
        }
        middle = middle.push(self.test_row(d));

        let body: E = if d.as_text {
            let editor = text_editor(&d.editor).on_action(Msg::Edit).font(Font::MONOSPACE).size(14).height(Fill);
            row![container(editor).width(Length::FillPortion(2)).height(Fill).padding(Padding { left: 10., bottom: 10., ..Padding::ZERO }), middle.width(Length::FillPortion(3))].into()
        } else {
            row![self.tree(d), middle.width(Fill), self.properties(d)].into()
        };
        column![top, body].into()
    }

    fn test_row<'a>(&'a self, d: &'a StyleDoc) -> E<'a> {
        let t = &self.test;
        let get = |k: &str| t.values.get(k).copied().unwrap_or(0.);
        let num = |label: &'static str, k: &'static str, max: f32| -> E {
            row![note(label), slider(0. ..=max.max(1.), get(k), move |v| Msg::TestValue(k, v)).step(1f32).width(90), text(format!("{}", get(k))).size(SMALL).width(26)].spacing(6).align_y(Center).into()
        };
        let yes = |label: &'static str, k: &'static str| -> E { checkbox(get(k) > 0.).label(label).on_toggle(move |v| Msg::TestValue(k, v as i32 as f32)).text_size(SMALL).size(15).into() };
        let screen = row![
            note("Screen"),
            pick_list(SIZES, Some(self.size), Msg::ScreenSize).text_size(SMALL),
            checkbox(self.bright).label("Bright").on_toggle(Msg::Bright).text_size(SMALL).size(15),
            checkbox(self.names).label("Outlines").on_toggle(Msg::Names).text_size(SMALL).size(15),
        ]
        .spacing(10)
        .align_y(Center);
        let values: E = if d.hud {
            let weapons: Vec<&str> = WEAPONS.iter().map(|w| w.name).collect();
            column![
                row![
                    num("Health", "health", 100.),
                    num("Armor", "armor", 100.),
                    num("Light", "flashlight", 100.),
                    num("Speed", "speed", 400.),
                    note("Weapon"),
                    pick_list(weapons, Some(WEAPONS[t.weapon].name), |n| Msg::TestWeapon(WEAPONS.iter().position(|w| w.name == n).unwrap_or(0))).text_size(SMALL).width(130),
                ]
                .spacing(14)
                .align_y(Center)
                .wrap()
                .vertical_spacing(6),
                row![
                    num("Clip", "clip", get("max_clip")),
                    num("Ammo", "ammo", get("max_ammo")),
                    num("Grenades", "ammo2", get("max_ammo2")),
                    yes("Choosing", "selecting"),
                    yes("Hurt", "hurt"),
                    yes("On target", "on_target"),
                    yes("Zoomed", "zoomed"),
                    yes("Dead", "dead"),
                    yes("Multiplayer", "multiplayer"),
                ]
                .spacing(14)
                .align_y(Center)
                .wrap()
                .vertical_spacing(6),
            ]
            .spacing(8)
            .into()
        } else {
            let mut pages = vec![FIRST_PAGE.to_string()];
            for p in d.all().iter().filter(|n| n.is("list")).filter_map(|n| n.get("on_page")) {
                if !pages.iter().any(|o| o.eq_ignore_ascii_case(p)) {
                    pages.push(p.into());
                }
            }
            let page = if t.page.is_empty() { FIRST_PAGE.to_string() } else { t.page.clone() };
            row![
                note("Page"),
                pick_list(pages, Some(page), Msg::TestPage).text_size(SMALL),
                checkbox(t.in_game).label("A game is paused").on_toggle(Msg::TestGame).text_size(SMALL).size(15),
                checkbox(t.multiplayer).label("Multiplayer").on_toggle(Msg::TestMulti).text_size(SMALL).size(15),
                note("3D maps, slideshows, film grain and animations are only seen in the game"),
            ]
            .spacing(14)
            .align_y(Center)
            .wrap()
            .vertical_spacing(6)
            .into()
        };
        container(column![values, screen].spacing(8)).padding(10).width(Fill).style(card).into()
    }

    fn tree<'a>(&'a self, d: &'a StyleDoc) -> E<'a> {
        let mut rows: Vec<E> = vec![];
        let entry = |label: String, hint: String, depth: usize, target: Option<Target>, faded: bool| -> E<'a> {
            let on = d.selected == target;
            let label = text(label).size(14).style(move |t: &Theme| if faded { dim(t) } else { text::Style::default() });
            let hint = text(hint).size(12).style(dim).wrapping(text::Wrapping::None);
            button(row![label, hint].spacing(7).align_y(Center))
                .padding(Padding { top: 4., bottom: 4., left: 8. + depth as f32 * 14., right: 4. })
                .width(Fill)
                .clip(true)
                .style(flat(on))
                .on_press(Msg::Select(target))
                .into()
        };
        rows.push(entry("General".into(), String::new(), 0, None, false));
        for (i, n) in d.bases.iter().enumerate().filter(|(_, n)| n.block.is_some()) {
            // what is changed here hides what it replaces
            if d.root.nodes.iter().any(|o| o.is(&n.key) && o.text().eq_ignore_ascii_case(n.text())) {
                continue;
            }
            rows.push(entry(label(n), format!("from {}", d.base_name), 0, Some(Target::Base(i)), true));
        }
        fn walk<'a>(nodes: &'a [crate::style::Node], at: &[usize], f: &mut dyn FnMut(&'a crate::style::Node, Vec<usize>)) {
            for (i, n) in nodes.iter().enumerate().filter(|(_, n)| n.block.is_some()) {
                let p = [at, &[i]].concat();
                f(n, p.clone());
                walk(n.children(), &p, f);
            }
        }
        walk(&d.root.nodes, &[], &mut |n, p| {
            let hint = if n.is("text") && !n.text().is_empty() { String::new() } else { hint(n) };
            rows.push(entry(label(n), hint, p.len() - 1, Some(Target::Own(p)), false));
        });

        let add = |key: &str| {
            let list = schema::addable(d.hud, key);
            let names: Vec<&'static str> = list.iter().map(|a| a.0).collect();
            (names, list)
        };
        let (names, list) = add("");
        let mut foot = column![
            pick_list(names, None::<&str>, move |n| Msg::Add(list.iter().find(|a| a.0 == n).unwrap().1)).placeholder(if d.hud { "+ Add to the HUD" } else { "+ Add to the menu" }).text_size(14).width(Fill)
        ]
        .spacing(6);
        if let Some(n) = d.own().and_then(|p| d.root.at(p)) {
            let (names, list) = add(&n.key);
            if !names.is_empty() {
                foot = foot.push(
                    pick_list(names, None::<&str>, move |n| Msg::Add(list.iter().find(|a| a.0 == n).unwrap().1))
                        .placeholder(format!("+ Add inside {}", label(n)))
                        .text_size(14)
                        .width(Fill),
                );
            }
        }
        container(column![scrollable(Column::with_children(rows).spacing(1).padding(Padding { right: 10., ..Padding::ZERO })).height(Fill), foot].spacing(8)).padding(10).width(250).height(Fill).style(panel).into()
    }

    fn properties<'a>(&'a self, d: &'a StyleDoc) -> E<'a> {
        let wrap = |c: Column<'a, Msg>| -> E<'a> {
            container(scrollable(c.spacing(7).padding(Padding { right: 14., ..Padding::ZERO })).height(Fill)).padding(12).width(360).height(Fill).style(panel).into()
        };
        if let Some(Target::Base(i)) = d.selected {
            let Some(n) = d.bases.get(i) else { return wrap(Column::new()) };
            return wrap(column![
                title(label(n)),
                note(format!("This comes from \"{}\", which this one is based on.", d.base_name)),
                button(text("Change it here").size(14)).padding([6, 14]).on_press(Msg::CopyBase(i)),
            ]);
        }
        let path = d.own().cloned().unwrap_or_default();
        let node = d.root.at(&path);
        let key = node.map_or("", |n| n.key.as_str());
        let children: &[crate::style::Node] = if path.is_empty() { &d.root.nodes } else { node.map_or(&[], |n| n.children()) };

        let mut c = Column::new();
        c = c.push(title(node.map_or("General".to_string(), |n| words(&n.key))));
        if let Some(n) = node {
            c = c.push(row![small("Copy", Some(Msg::Duplicate)), small("Up", Some(Msg::Shift(true))), small("Down", Some(Msg::Shift(false))), small("Remove", Some(Msg::Delete))].spacing(6));
            if let Some((l, kind)) = schema::value_of(d.hud, key) {
                c = c.push(field(l, if kind == Kind::Cond { COND_HELP } else { "" }, self.editor(d, kind, "", n.text(), &[], None, Msg::Rename), None));
            }
        }

        let free = schema::free_kind(key);
        let known = schema::settings(d.hud, key);
        for (i, n) in children.iter().enumerate().filter(|(_, n)| n.block.is_none()) {
            if let Some(kind) = free {
                let name = text_input("name", &n.key).on_input(move |v| Msg::SetKeyAt(i, v)).size(SMALL).width(112);
                let what = self.editor(d, kind, &format!("free {i}"), n.text(), &[], Some(i), move |v| Msg::SetAt(i, v));
                c = c.push(row![name, what, button(text("x").size(12)).padding([2, 6]).style(flat(false)).on_press(Msg::RemoveAt(i))].spacing(6).align_y(Center));
                c = self.color_panel(d, c, kind, &format!("free {i}"), n.text(), i);
                continue;
            }
            let s: Option<&Setting> = known.iter().find(|s| n.is(s.key)).copied();
            let kind = s.map_or(Kind::Text, |s| s.kind);
            let tip = match (s, kind) {
                (Some(s), Kind::Cond) if s.help.len() < 40 => COND_HELP,
                (Some(s), _) => s.help,
                (None, _) => "The devkit doesn't know this one",
            };
            let id = format!("{} {i}", n.key);
            let what = self.editor(d, kind, &id, n.text(), &[], Some(i), move |v| Msg::SetAt(i, v));
            c = c.push(field(words(&n.key), tip, what, Some(Msg::RemoveAt(i))));
            c = self.color_panel(d, c, kind, &id, n.text(), i);
        }

        if let Some(kind) = free {
            let name = (1..).map(|i| format!("{}{i}", if kind == Kind::Color { "color" } else { "weapon_name" })).find(|n| !children.iter().any(|c| c.is(n))).unwrap();
            c = c.push(small("+ Add", Some(Msg::AddRow(name))));
            if kind == Kind::Color {
                c = c.push(note("Use these names wherever a color is needed. A number behind the name is its opacity, such as: accent 120"));
            } else {
                c = c.push(note("Better names for weapons and items, such as weapon_9mmAR"));
            }
        } else {
            let more: Vec<String> = known.iter().filter(|s| s.key == "image" && key == "background" || !children.iter().any(|n| n.block.is_none() && n.is(s.key))).map(|s| s.key.to_string()).collect();
            if !more.is_empty() {
                c = c.push(Space::new().height(4));
                c = c.push(pick_list(more, None::<String>, Msg::AddRow).placeholder("+ Add a setting").text_size(14).width(Fill));
            }
        }
        wrap(c)
    }

    /// The right control for a kind of setting
    fn editor<'a>(&'a self, d: &'a StyleDoc, kind: Kind, id: &str, now: &str, _: &[()], at: Option<usize>, set: impl Fn(String) -> Msg + Clone + 'a) -> E<'a> {
        let now = now.to_string();
        let input = |hint: &str| text_input(hint, &now.replace('\n', "\\n")).on_input({ let set = set.clone(); move |v| set(v.replace("\\n", "\n")) }).size(SMALL).width(Fill);
        let list = |options: Vec<String>, now: String| -> E<'a> {
            let set = set.clone();
            pick_list(options, Some(now), set).text_size(SMALL).width(Fill).into()
        };
        match kind {
            Kind::Text => input("").into(),
            Kind::Cond => input("always").into(),
            Kind::Bool => {
                let set = set.clone();
                checkbox(scene::truth(&now)).on_toggle(move |v| set(if v { "1" } else { "0" }.into())).size(17).into()
            }
            Kind::Num(a, b, step) => {
                let v = scene::number(&now);
                let set = set.clone();
                let digits = if step >= 1. { 0 } else if step >= 0.1 { 1 } else { 2 };
                row![slider(a.min(v)..=b.max(v), v, move |v| set(trim(format!("{v:.digits$}")))).step(step).width(Fill), input("").width(56)].spacing(8).align_y(Center).into()
            }
            Kind::Len => {
                let v = scene::number(&now);
                let percent = now.trim().ends_with('%');
                let step = move |by: f32| trim(format!("{:.1}{}", v + by, if percent { "%" } else { "" }));
                let (less, more) = (set.clone()(step(-1.)), set.clone()(step(1.)));
                let b = |s: &'static str, m| button(text(s).size(SMALL)).padding([3, 9]).style(quiet).on_press(m);
                row![b("-", less), input(""), b("+", more)].spacing(5).align_y(Center).into()
            }
            Kind::One(o) => list(o.iter().map(|s| s.to_string()).collect(), now),
            Kind::Font => list(d.fonts(), now),
            Kind::Face => list(self.families.clone(), now),
            Kind::Value => list(VALUES.iter().map(|s| s.to_string()).collect(), now),
            Kind::Map => list(self.open.as_ref().map(|m| m.maps.clone()).unwrap_or_default(), now),
            Kind::Anchor => {
                let a = scene::Anchor::parse(&now);
                let mut rows = Column::new().spacing(2);
                for (y, v) in ["top", "center", "bottom"].into_iter().enumerate() {
                    let mut r = Row::new().spacing(2);
                    for (x, h) in ["left", "center", "right"].into_iter().enumerate() {
                        let on = (if a.left { 0 } else if a.right { 2 } else { 1 }, if a.top { 0 } else if a.bottom { 2 } else { 1 }) == (x, y);
                        let value = match (h, v) {
                            ("center", "center") => "center".to_string(),
                            _ => format!("{h} {v}"),
                        };
                        r = r.push(button(Space::new().width(20).height(10)).padding(0).style(move |t: &Theme, s| {
                            let c = if on { t.palette().primary } else { Color { a: if s == button::Status::Hovered { 0.3 } else { 0.13 }, ..Color::WHITE } };
                            button::Style { background: Some(c.into()), border: Border { radius: 2.into(), ..Border::default() }, ..Default::default() }
                        }).on_press(set.clone()(value)));
                    }
                    rows = rows.push(r);
                }
                row![rows, note(now)].spacing(10).align_y(Center).width(Fill).into()
            }
            Kind::Picture => row![input("none"), small("Pick", Some(Msg::PickPicture("file", at)))].spacing(5).align_y(Center).into(),
            Kind::Color => {
                let c = scene::palette_color(&scene::palette(&d.all()), &now).unwrap_or([255, 0, 255, 255]);
                row![swatch(c, 30., Msg::OpenColor(Some(id.to_string()))), input("none")].spacing(6).align_y(Center).into()
            }
        }
    }

    fn color_panel<'a>(&'a self, d: &'a StyleDoc, c: Column<'a, Msg>, kind: Kind, id: &str, now: &str, at: usize) -> Column<'a, Msg> {
        if kind != Kind::Color || self.open_color.as_deref() != Some(id) {
            return c;
        }
        let palette = scene::palette(&d.all());
        c.push(color_mixer(&palette, now, move |v| Msg::SetAt(at, v)))
    }

    // ------------------------------------------------------------ Picture

    fn picture_page<'a>(&'a self, m: &'a Mod) -> E<'a> {
        let own = m.picture.lines.sections();
        let everywhere = self.map == "default";
        let mut left = Column::new().spacing(2);
        let mut shown = own.clone();
        for (_, k, _) in m.fog.lines.entries() {
            if !shown.iter().any(|s| s.eq_ignore_ascii_case(k)) {
                shown.push(k.to_string());
            }
        }
        if !shown.contains(&self.map) {
            shown.push(self.map.clone());
        }
        for s in shown {
            let label = if s == "default" { "All maps".to_string() } else { s.clone() };
            left = left.push(button(text(label).size(14)).width(Fill).padding([6, 10]).style(flat(s == self.map)).on_press(Msg::Map(s)));
        }
        let left = container(
            column![
                title("Where"),
                scrollable(left).height(Fill),
                pick_list(m.maps.as_slice(), None::<String>, Msg::AddMap).placeholder("+ Only for one map").text_size(14).width(Fill),
            ]
            .spacing(10),
        )
        .padding(12)
        .width(220)
        .height(Fill)
        .style(panel);

        let of = |k: &str| m.picture.lines.get_in(&self.map, k).or_else(|| m.picture.lines.get_in("default", k));
        let value = |k: &str| of(k).map_or(schema::picture_default(k), scene::number);
        let tint = |k: &str, d: Rgba| of(k).and_then(scene::plain_color).unwrap_or(d);
        let (t, s) = (tint("tint", [255; 4]), tint("shadow_tint", [0; 4]));
        let norm = |c: Rgba| [0, 1, 2].map(|i| c[i] as f32 / 255.);
        let photo = self.photo.graded(&crate::grade::Look { get: &value, tint: norm(t), shadow: norm(s) });
        let middle = column![
            container(image(photo).width(Fill).height(Fill).content_fit(iced::ContentFit::Contain)).height(Fill),
            row![small("Use another picture", Some(Msg::PickPhoto)), note("A rough look. Light beams, dust and fog are only seen in the game, and all of this needs the Vulkan renderer.")].spacing(10).align_y(Center),
        ]
        .spacing(10)
        .padding(14)
        .width(Fill);

        let mut c = column![title(if everywhere { "All maps".to_string() } else { format!("Only {}", self.map) })].spacing(8);
        if !everywhere {
            c = c.push(small("Remove the picture settings of this map", own.contains(&self.map).then_some(Msg::RemoveMap)));
        }
        c = c.push(note("x gives a setting back to all maps, or to the player."));
        let reset = |k: &'static str| m.picture.lines.get_in(&self.map, k).map(|_| Msg::Look(k, None));
        c = c.push(field("Eye adapts", "Eyes get used to light and darkness", checkbox(value("auto_exposure") != 0.).on_toggle(|v| Msg::Look("auto_exposure", Some((v as i32).to_string()))).size(17).into(), reset("auto_exposure")));
        for (key, a, b, step, label, tip) in schema::PICTURE.iter().copied() {
            let v = value(key);
            let what = row![
                slider(a.min(v)..=b.max(v), v, move |v| Msg::Look(key, Some(trim(format!("{v:.2}"))))).step(step).width(Fill),
                text(trim(format!("{v:.2}"))).size(SMALL).width(36)
            ]
            .spacing(8)
            .align_y(Center);
            c = c.push(field(label, tip, what.into(), reset(key)));
        }
        for (key, label, tip, now) in [("tint", "Color over all", "White changes nothing", t), ("shadow_tint", "Color in the dark", "Black changes nothing", s)] {
            let what = row![swatch(now, 30., Msg::OpenColor(Some(key.into()))), note(format!("{} {} {}", now[0], now[1], now[2]))].spacing(8).align_y(Center).width(Fill);
            c = c.push(field(label, tip, what.into(), reset(key)));
            if self.open_color.as_deref() == Some(key) {
                c = c.push(rgb_mixer(now, move |r| Msg::Look(key, Some(format!("{} {} {}", r[0], r[1], r[2])))));
            }
        }

        // fog.lst: dust, then maybe color and density
        let line = m.fog.lines.get(&self.map).or_else(|| m.fog.lines.get("default"));
        let n: Vec<f32> = line.unwrap_or("1").split_whitespace().map(scene::number).collect();
        let n: [f32; 5] = std::array::from_fn(|i| n.get(i).copied().unwrap_or([1., 150., 160., 170., 0.][i]));
        let write = move |n: [f32; 5]| Msg::Fog(Some(if n[4] > 0. { format!("{} {} {} {} {}", trim(format!("{:.2}", n[0])), n[1], n[2], n[3], trim(format!("{:.1}", n[4]))) } else { trim(format!("{:.2}", n[0])) }));
        let fog_color = [n[1] as u8, n[2] as u8, n[3] as u8, 255];
        let with = move |i: usize, v: f32| {
            let mut n = n;
            n[i] = v;
            write(n)
        };
        c = c.push(Space::new().height(6)).push(title("Fog"));
        if m.fog.lines.get(&self.map).is_some() {
            c = c.push(small("Remove this fog setting", Some(Msg::Fog(None))));
        }
        c = c.push(field("Density", "0 is none, 10 is thick, 40 hides the other side of a room", row![slider(0. ..=40f32.max(n[4]), n[4], move |v| with(4, v)).step(0.5f32).width(Fill), text(trim(format!("{:.1}", n[4]))).size(SMALL).width(36)].spacing(8).align_y(Center).into(), None));
        c = c.push(field("Dust", "Multiplies the dust from above: 1 is normal, 0 is clean air", row![slider(0. ..=5f32.max(n[0]), n[0], move |v| with(0, v)).step(0.1f32).width(Fill), text(trim(format!("{:.1}", n[0]))).size(SMALL).width(36)].spacing(8).align_y(Center).into(), None));
        if n[4] > 0. {
            c = c.push(field("Color", "", swatch(fog_color, 30., Msg::OpenColor(Some("fog".into()))), None));
            if self.open_color.as_deref() == Some("fog") {
                c = c.push(rgb_mixer(fog_color, move |r| write([n[0], r[0] as f32, r[1] as f32, r[2] as f32, n[4]])));
            }
        }
        let right = container(scrollable(c.padding(Padding { right: 14., ..Padding::ZERO })).height(Fill)).padding(12).width(380).height(Fill).style(panel);
        row![left, middle, right].into()
    }

    // ------------------------------------------------------------ Damage and health

    fn balance_page<'a>(&'a self, m: &'a Mod) -> E<'a> {
        // sk_name1, sk_name2 and sk_name3 are easy, medium and hard
        let mut groups: Vec<(String, [Option<String>; 3])> = vec![];
        let find = self.filter.to_lowercase();
        for (_, k, v) in m.skill.lines.entries() {
            let Some(base) = k.strip_suffix(['1', '2', '3']).filter(|k| k.starts_with("sk_")) else { continue };
            let i = (k.as_bytes()[k.len() - 1] - b'1') as usize;
            if groups.last().is_none_or(|g| g.0 != base) {
                match groups.iter().position(|g| g.0 == base) {
                    Some(at) => {
                        let g = groups.remove(at);
                        groups.push(g);
                    }
                    None => groups.push((base.into(), [None, None, None])),
                }
            }
            groups.last_mut().unwrap().1[i] = Some(v.into());
        }
        if groups.is_empty() {
            return container(text("There is no skill.cfg, neither in the mod nor in Half-Life.")).center(Fill).into();
        }
        groups.retain(|g| find.split_whitespace().all(|w| nice_skill(&g.0).to_lowercase().contains(w) || g.0.contains(w)));
        let count = groups.len();
        let mut c = Column::new().spacing(5);
        for (base, v) in groups {
            let mut r = row![text(nice_skill(&base)).size(14).width(300)].spacing(10).align_y(Center);
            for (i, v) in v.into_iter().enumerate() {
                let key = format!("{base}{}", i + 1);
                r = r.push(match v {
                    Some(v) => E::from(text_input("", &v).on_input(move |v| Msg::Skill(key.clone(), v)).size(14).width(90)),
                    None => Space::new().width(90).into(),
                });
            }
            c = c.push(r);
        }
        let head = |s| container(note(s)).width(90);
        let list = column![
            row![text_input("Search, such as: headcrab, shotgun, health", &self.filter).on_input(Msg::Filter).size(14).width(300), head("Easy"), head("Medium"), head("Hard")].spacing(10).align_y(Center),
            scrollable(container(c).padding(Padding { right: 16., bottom: 10., ..Padding::ZERO })).height(Fill),
            note(format!("{count} values. The game reads them when a map starts.")),
        ]
        .spacing(10);
        container(list).padding(18).center_x(Fill).height(Fill).into()
    }
}

const COND_HELP: &str = "Such as: health<=25, clip=0, armor, !zoomed. Several with spaces between them must all be true. Without spaces around < = >";

fn label(n: &crate::style::Node) -> String {
    let kind = match n.key.to_ascii_lowercase().as_str() {
        "state" => "When".to_string(),
        "palette" => "Color names".into(),
        "names" => "Weapon names".into(),
        "submenus" => "Other pages".into(),
        "buttons" => "Look of buttons".into(),
        "classic" => "Half-Life parts".into(),
        "point" => "Camera point".into(),
        k => words(k),
    };
    if n.text().is_empty() { kind } else if n.is("state") || n.is("font") || n.is("map") || n.is("gradient") { format!("{kind} {}", n.text()) } else { n.text().into() }
}

fn hint(n: &crate::style::Node) -> String {
    let s = n.get("text").or(n.get("value")).or(n.get("file")).or(n.get("sprite")).or(n.get("action")).or(n.get("page")).unwrap_or("");
    let s = if s.is_empty() && !n.text().is_empty() && !["state", "font", "map", "gradient"].iter().any(|k| n.is(k)) { &n.key } else { s };
    s.chars().take(20).collect()
}

/// 1.50 becomes 1.5, 2.00 becomes 2
pub fn trim(s: String) -> String {
    let (n, end) = s.strip_suffix('%').map_or((s.as_str(), ""), |n| (n, "%"));
    let n = if n.contains('.') { n.trim_end_matches('0').trim_end_matches('.') } else { n };
    let n = if n == "-0" || n.is_empty() { "0" } else { n };
    format!("{n}{end}")
}

pub fn nice_skill(s: &str) -> String {
    let s = s.trim_start_matches("sk_");
    let s = s.strip_prefix("plr_").map_or(s.to_string(), |r| format!("player {r}"));
    words(&s.replace("dmg", "damage").replace("agrunt", "alien grunt").replace("hgrunt", "soldier").replace("bullsquid", "bullsquid").replace("islave", "vortigaunt").replace("hassassin", "assassin"))
}

fn swatch<'a>(c: Rgba, w: f32, m: Msg) -> E<'a> {
    let s = color(c);
    button(Space::new().width(w).height(18))
        .padding(0)
        .style(move |_, st| button::Style {
            background: Some(s.into()),
            border: Border { radius: 4.into(), width: 1., color: Color { a: if st == button::Status::Hovered { 0.9 } else { 0.4 }, ..Color::WHITE } },
            ..Default::default()
        })
        .on_press(m)
        .into()
}

fn channels<'a>(c: Rgba, count: usize, set: impl Fn(Rgba) -> Msg + Clone + 'a) -> Column<'a, Msg> {
    let mut col = Column::new().spacing(5);
    for (i, name) in ["Red", "Green", "Blue", "Opacity"].into_iter().enumerate().take(count) {
        let set = set.clone();
        let s = slider(0..=255u8, c[i], move |v| {
            let mut c = c;
            c[i] = v;
            set(c)
        });
        col = col.push(row![container(note(name)).width(52), s.width(Fill), text(c[i].to_string()).size(SMALL).width(26)].spacing(8).align_y(Alignment::Center));
    }
    col
}

fn rgb_mixer<'a>(c: Rgba, set: impl Fn(Rgba) -> Msg + Clone + 'a) -> E<'a> {
    container(channels(c, 3, set)).padding(10).style(card_inside).into()
}

fn card_inside(_: &Theme) -> container::Style {
    container::Style { background: Some(Color::from_rgb8(42, 47, 53).into()), border: Border { radius: 6.into(), ..Border::default() }, ..Default::default() }
}

/// Sliders, and the colors that have a name
fn color_mixer<'a>(palette: &[(String, Rgba)], now: &str, set: impl Fn(String) -> Msg + Clone + 'a) -> E<'a> {
    let c = scene::palette_color(palette, now).unwrap_or([255; 4]);
    // the opacity of a named color can change without losing its name
    let name = palette.iter().map(|p| p.0.clone()).find(|n| {
        let now = now.to_lowercase();
        now == n.to_lowercase() || now.strip_prefix(&n.to_lowercase()).is_some_and(|r| r.starts_with(' '))
    });
    let s = set.clone();
    let sliders = channels(c, 4, move |n| {
        s(match &name {
            Some(name) if n[..3] == c[..3] => format!("{name} {}", n[3]),
            _ if n[3] == 255 => format!("{} {} {}", n[0], n[1], n[2]),
            _ => format!("{} {} {} {}", n[0], n[1], n[2], n[3]),
        })
    });
    let mut chips = Row::new().spacing(5);
    for (name, c) in palette {
        let b = tooltip(swatch([c[0], c[1], c[2], 255], 22., set(name.clone())), container(text(name.clone()).size(12)).padding(5).style(container::rounded_box), tooltip::Position::Top);
        chips = chips.push(b);
    }
    chips = chips.push(small("none", Some(set("none".into()))));
    container(column![sliders, chips.wrap()].spacing(8)).padding(10).style(card_inside).into()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn numbers() {
        assert_eq!(trim("1.50".into()), "1.5");
        assert_eq!(trim("2.00".into()), "2");
        assert_eq!(trim("10".into()), "10");
        assert_eq!(trim("12.0%".into()), "12%");
        assert_eq!(trim("-0.0".into()), "0");
        assert_eq!(nice_skill("sk_hgrunt_health"), "Soldier health");
    }
}

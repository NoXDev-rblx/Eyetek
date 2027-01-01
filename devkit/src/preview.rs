//! The picture of a HUD or menu in the window, where things are picked and dragged.

use crate::Msg;
use crate::assets::Assets;
use crate::scene::{Hit, Item, Rect, Rgba, Scene, Side, Target};
use iced::widget::canvas::{self, Action, Event, Frame, Geometry, Path, Stroke, Text, gradient};
use iced::{Color, Font, Pixels, Point, Rectangle, Renderer, Size, Theme, font, mouse};
use std::collections::HashSet;
use std::sync::Mutex;

pub struct Preview<'a> {
    pub scene: Scene,
    pub assets: &'a Assets,
    pub selected: Option<Target>,
    /// A picture lies below, so no room is needed
    pub on_picture: bool,
    pub bright: bool,
    pub names: bool,
}

#[derive(Default)]
pub struct State {
    press: Option<Press>,
}

struct Press {
    at: Point,
    resize: bool,
    moved: bool,
    /// Picked when the mouse is let go without moving
    next: Option<Target>,
}

pub fn color(c: Rgba) -> Color {
    Color::from_rgba8(c[0], c[1], c[2], c[3] as f32 / 255.)
}

/// iced wants names of fonts that live forever
pub fn family(name: &str) -> &'static str {
    static NAMES: Mutex<Option<HashSet<&'static str>>> = Mutex::new(None);
    let mut lock = NAMES.lock().unwrap();
    let set = lock.get_or_insert_default();
    if let Some(n) = set.get(name) {
        return n;
    }
    let n: &'static str = Box::leak(name.to_string().into_boxed_str());
    set.insert(n);
    n
}

/// iced draws pictures over everything else in a canvas, so one that fills the screen has to be a layer below
pub fn take_backdrop(s: &mut Scene, assets: &Assets) -> Option<iced::widget::image::Handle> {
    let i = s.items.iter().take(2).position(|i| matches!(i, Item::Pic { r, .. } if r.w >= s.w && r.h >= s.h))?;
    let Item::Pic { pic, c, .. } = s.items.drain(..=i).last()? else { return None };
    assets.handle(&pic, c)
}

fn iced_font(f: &crate::scene::Font) -> Font {
    Font {
        family: font::Family::Name(family(&f.family)),
        weight: match f.weight {
            0..=149 => font::Weight::Thin,
            150..=249 => font::Weight::ExtraLight,
            250..=349 => font::Weight::Light,
            350..=449 => font::Weight::Normal,
            450..=549 => font::Weight::Medium,
            550..=649 => font::Weight::Semibold,
            650..=749 => font::Weight::Bold,
            750..=849 => font::Weight::ExtraBold,
            _ => font::Weight::Black,
        },
        stretch: font::Stretch::Normal,
        style: if f.italic { font::Style::Italic } else { font::Style::Normal },
    }
}

/// What a click picks. The whole group first, then what is inside
pub fn pick(hits: &[Hit], screen: (f32, f32), x: f32, y: f32, selected: Option<&Target>) -> (Option<Target>, Option<Target>) {
    let big = |r: &Rect| r.w * r.h > screen.0 * screen.1 * 0.9;
    let under: Vec<&Hit> = hits.iter().rev().filter(|h| h.r.has(x, y)).collect();
    let Some(top) = under.iter().find(|h| !big(&h.r)).or(under.first()) else { return (None, None) };
    let root = |t: &Target| match t {
        Target::Own(p) => Target::Own(p[..1].to_vec()),
        b => b.clone(),
    };
    let Some(sel) = selected.filter(|s| under.iter().any(|h| h.target == **s && !big(&h.r))) else {
        return (Some(root(&top.target)), None);
    };
    let next = match (&top.target, sel) {
        (Target::Own(t), Target::Own(s)) if t.len() > s.len() && t.starts_with(s) => Target::Own(t[..s.len() + 1].to_vec()),
        (t, _) => root(t),
    };
    (Some(sel.clone()), (next != *sel).then_some(next))
}

impl Preview<'_> {
    fn scale(&self, bounds: Rectangle) -> f32 {
        bounds.width / self.scene.w
    }

    fn selected_hit(&self) -> Option<&Hit> {
        let s = self.selected.as_ref()?;
        self.scene.hits.iter().rev().find(|h| h.target == *s)
    }

    /// The corner that changes the size
    fn handle(&self, k: f32) -> Option<Rectangle> {
        let r = self.selected_hit()?.r;
        Some(Rectangle::new(Point::new((r.x + r.w) * k - 5., (r.y + r.h) * k - 5.), Size::new(11., 11.)))
    }
}

impl canvas::Program<Msg> for Preview<'_> {
    type State = State;

    fn update(&self, state: &mut State, event: &Event, bounds: Rectangle, cursor: mouse::Cursor) -> Option<Action<Msg>> {
        let k = self.scale(bounds);
        match event {
            Event::Mouse(mouse::Event::ButtonPressed(mouse::Button::Left)) => {
                let at = cursor.position_in(bounds)?;
                let resize = self.handle(k).is_some_and(|h| h.contains(at));
                let (now, next) = if resize { (self.selected.clone(), None) } else { pick(&self.scene.hits, (self.scene.w, self.scene.h), at.x / k, at.y / k, self.selected.as_ref()) };
                state.press = now.is_some().then_some(Press { at, resize, moved: false, next });
                let hit = self.scene.hits.iter().rev().find(|h| Some(&h.target) == now.as_ref()).cloned();
                Some(Action::publish(Msg::Grab(now, hit)).and_capture())
            }
            Event::Mouse(mouse::Event::CursorMoved { .. }) => {
                let p = state.press.as_mut()?;
                let at = cursor.position_from(bounds.position())?;
                let (dx, dy) = (at.x - p.at.x, at.y - p.at.y);
                if !p.moved && dx.abs() + dy.abs() < 4. {
                    return None;
                }
                p.moved = true;
                Some(Action::publish(Msg::Drag { dx: dx / k, dy: dy / k, resize: p.resize }).and_capture())
            }
            Event::Mouse(mouse::Event::ButtonReleased(mouse::Button::Left)) => {
                let p = state.press.take()?;
                match p.next {
                    Some(t) if !p.moved => Some(Action::publish(Msg::Grab(Some(t), None)).and_capture()),
                    _ => Some(Action::publish(Msg::Drop)),
                }
            }
            _ => None,
        }
    }

    fn mouse_interaction(&self, state: &State, bounds: Rectangle, cursor: mouse::Cursor) -> mouse::Interaction {
        let Some(at) = cursor.position_in(bounds) else { return mouse::Interaction::default() };
        let k = self.scale(bounds);
        if state.press.as_ref().is_some_and(|p| p.resize) || self.handle(k).is_some_and(|h| h.contains(at)) {
            return mouse::Interaction::ResizingDiagonallyDown;
        }
        if state.press.as_ref().is_some_and(|p| p.moved) {
            return mouse::Interaction::Grabbing;
        }
        if self.scene.hits.iter().any(|h| h.r.has(at.x / k, at.y / k)) { mouse::Interaction::Pointer } else { mouse::Interaction::default() }
    }

    fn draw(&self, _: &State, renderer: &Renderer, _: &Theme, bounds: Rectangle, _: mouse::Cursor) -> Vec<Geometry> {
        let k = self.scale(bounds);
        let mut back = Frame::new(renderer, bounds.size());
        let full = Rect::new(0., 0., self.scene.w, self.scene.h);
        if !self.on_picture {
            room(&mut back, bounds.size(), self.bright);
        }

        let mut f = Frame::new(renderer, bounds.size());
        for i in &self.scene.items {
            draw_item(&mut f, i, k, self.assets);
        }

        let mut top = Frame::new(renderer, bounds.size());
        let line = |c, w| Stroke::default().with_color(c).with_width(w);
        let inside = |h: &Hit| Rectangle::new(Point::new(h.r.x * k, h.r.y * k), Size::new(h.r.w * k, h.r.h * k));
        if self.names {
            for h in self.scene.hits.iter().filter(|h| h.r != full) {
                let b = inside(h);
                top.stroke_rectangle(b.position(), b.size(), line(Color::from_rgba(0.5, 0.8, 1., 0.35), 1.));
            }
        }
        if let Some(h) = self.selected_hit() {
            let b = inside(h);
            let c = Color::from_rgb(0.35, 0.75, 1.);
            if h.parent != full {
                let p = h.parent;
                top.stroke_rectangle(Point::new(p.x * k, p.y * k), Size::new(p.w * k, p.h * k), line(Color { a: 0.4, ..c }, 1.));
            }
            top.stroke_rectangle(b.position(), b.size(), line(c, 2.));
            if let Some(h) = self.handle(k) {
                top.fill_rectangle(h.position(), h.size(), Color::WHITE);
                top.stroke_rectangle(h.position(), h.size(), line(c, 1.5));
            }
        }
        vec![back.into_geometry(), f.into_geometry(), top.into_geometry()]
    }
}

/// A simple room, so that a HUD isn't seen on nothing
fn room(f: &mut Frame, s: Size, bright: bool) {
    let (a, b, floor) = if bright {
        (Color::from_rgb8(168, 190, 205), Color::from_rgb8(214, 205, 180), Color::from_rgb8(150, 138, 112))
    } else {
        (Color::from_rgb8(34, 40, 46), Color::from_rgb8(66, 70, 70), Color::from_rgb8(40, 40, 38))
    };
    let sky = gradient::Linear::new(Point::ORIGIN, Point::new(0., s.height)).add_stop(0., a).add_stop(1., b);
    f.fill_rectangle(Point::ORIGIN, s, sky);
    let horizon = s.height * 0.6;
    f.fill(&Path::new(|p| {
        p.move_to(Point::new(0., s.height));
        p.line_to(Point::new(0., s.height * 0.92));
        p.line_to(Point::new(s.width * 0.32, horizon));
        p.line_to(Point::new(s.width * 0.68, horizon));
        p.line_to(Point::new(s.width, s.height * 0.92));
        p.line_to(Point::new(s.width, s.height));
        p.close();
    }), floor);
    let c = Color { a: 0.25, ..Color::BLACK };
    let line = Stroke::default().with_color(c).with_width(1.5);
    f.stroke_rectangle(Point::new(s.width * 0.32, s.height * 0.26), Size::new(s.width * 0.36, horizon - s.height * 0.26), line);
    for (x, y, tx, ty) in [(0., 0.92, 0.32, 0.6), (1., 0.92, 0.68, 0.6), (0., 0., 0.32, 0.26), (1., 0., 0.68, 0.26)] {
        f.stroke(&Path::line(Point::new(s.width * x, s.height * y), Point::new(s.width * tx, s.height * ty)), line);
    }
}

fn draw_item(f: &mut Frame, i: &Item, k: f32, assets: &Assets) {
    let at = |r: &Rect| (Point::new(r.x * k, r.y * k), Size::new(r.w * k, r.h * k));
    match i {
        Item::Rect { r, c, round } => {
            let (p, s) = at(r);
            if *round > 0. {
                f.fill(&Path::rounded_rectangle(p, s, (round * k).into()), color(*c));
            } else {
                f.fill_rectangle(p, s, color(*c));
            }
        }
        Item::Border { r, c, round, width } => {
            let w = width * k;
            let (p, s) = at(r);
            let p = Point::new(p.x + w / 2., p.y + w / 2.);
            let s = Size::new((s.width - w).max(0.), (s.height - w).max(0.));
            f.stroke(&Path::rounded_rectangle(p, s, ((round - width / 2.).max(0.) * k).into()), Stroke::default().with_color(color(*c)).with_width(w));
        }
        Item::Pic { r, pic, c } => {
            if let Some(h) = assets.handle(pic, *c) {
                let (p, s) = at(r);
                f.draw_image(Rectangle::new(p, s), canvas::Image::new(h));
            }
        }
        Item::Fade { r, c, from } => fade(f, *r, *c, *from, k),
        Item::Vignette { r, c } => {
            let soft = [c[0], c[1], c[2], (c[3] as f32 * 0.7) as u8];
            let (w, h) = (r.w * 0.35, r.h * 0.4);
            for (r, side) in [
                (Rect::new(r.x, r.y, w, r.h), Side::Left),
                (Rect::new(r.x + r.w - w, r.y, w, r.h), Side::Right),
                (Rect::new(r.x, r.y, r.w, h), Side::Top),
                (Rect::new(r.x, r.y + r.h - h, r.w, h), Side::Bottom),
            ] {
                fade(f, r, soft, side, k);
            }
        }
        Item::Text { x, y, text, font, c, shadow } => {
            let mut passes = vec![(0., 0., color(*c))];
            if font.glow > 0. {
                let g = Color { a: c[3] as f32 / 255. * 0.14, ..color(*c) };
                let d = (font.glow * 0.5).max(1.);
                passes.splice(0..0, [(-d, 0., g), (d, 0., g), (0., -d, g), (0., d, g), (-d, -d, g), (d, d, g), (d, -d, g), (-d, d, g)]);
            }
            if *shadow {
                let d = (font.tall / 14.).max(1.).min(4.);
                passes.insert(0, (d, d, Color { a: c[3] as f32 / 255. * 0.75, ..Color::BLACK }));
            }
            for (dx, dy, c) in passes {
                let base = Text {
                    content: text.clone(),
                    position: Point::new((x + dx) * k, (y + dy) * k),
                    color: c,
                    size: Pixels(font.em * k),
                    line_height: iced::widget::text::LineHeight::Absolute(Pixels(font.tall * k)),
                    font: iced_font(font),
                    ..Text::default()
                };
                if font.spacing == 0. {
                    f.fill_text(base);
                    continue;
                }
                let mut px = x + dx;
                for ch in text.chars() {
                    f.fill_text(Text { content: ch.to_string(), position: Point::new(px * k, (y + dy) * k), ..base.clone() });
                    px += assets.advance(font, ch) + font.spacing;
                }
            }
        }
    }
}

fn fade(f: &mut Frame, r: Rect, c: Rgba, from: Side, k: f32) {
    let (x, y, x2, y2) = (r.x * k, r.y * k, (r.x + r.w) * k, (r.y + r.h) * k);
    let (a, b) = match from {
        Side::Left => (Point::new(x, y), Point::new(x2, y)),
        Side::Right => (Point::new(x2, y), Point::new(x, y)),
        Side::Top => (Point::new(x, y), Point::new(x, y2)),
        Side::Bottom => (Point::new(x, y2), Point::new(x, y)),
    };
    let col = color(c);
    // the same soft curve as in the game
    let mut g = gradient::Linear::new(a, b);
    for i in 0..=6 {
        let t = i as f32 / 6.;
        g = g.add_stop(t, Color { a: col.a * (1. - t * t * (3. - 2. * t)), ..col });
    }
    f.fill_rectangle(Point::new(x, y), Size::new(x2 - x, y2 - y), g);
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn picking() {
        let screen = Rect::new(0., 0., 100., 100.);
        let hit = |p: &[usize], r| Hit { target: Target::Own(p.to_vec()), r, parent: screen };
        let hits = [hit(&[0], Rect::new(10., 10., 40., 40.)), hit(&[0, 1], Rect::new(12., 12., 10., 10.)), hit(&[1], screen)];
        let own = |p: &[usize]| Some(Target::Own(p.to_vec()));
        assert_eq!(pick(&hits, (100., 100.), 15., 15., None), (own(&[0]), None));
        assert_eq!(pick(&hits, (100., 100.), 15., 15., own(&[0]).as_ref()), (own(&[0]), own(&[0, 1])));
        assert_eq!(pick(&hits, (100., 100.), 15., 15., own(&[0, 1]).as_ref()), (own(&[0, 1]), own(&[0])));
        // something that covers the screen only when there is nothing else
        assert_eq!(pick(&hits, (100., 100.), 80., 80., None), (own(&[1]), None));
    }
}

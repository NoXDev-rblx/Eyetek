//! Which settings every block has, and how to edit them.

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Kind {
    Text,
    /// Units or percent
    Len,
    Num(f32, f32, f32),
    Bool,
    Color,
    Font,
    One(&'static [&'static str]),
    Anchor,
    Value,
    Cond,
    Picture,
    Map,
    Face,
}

#[derive(Debug)]
pub struct Setting {
    pub key: &'static str,
    pub kind: Kind,
    /// What the game uses when it isn't written
    pub default: &'static str,
    pub help: &'static str,
}

const fn s(key: &'static str, kind: Kind, default: &'static str, help: &'static str) -> Setting {
    Setting { key, kind, default, help }
}

use Kind::*;

const CASE: Kind = One(&["normal", "upper", "lower"]);
const DOWN_ACROSS: Kind = One(&["down", "across"]);

const PLACE: &[Setting] = &[
    s("anchor", Anchor, "left top", "Side of the screen or group that x and y start from"),
    s("x", Len, "0", "Distance from that side, in units or %"),
    s("y", Len, "0", "Distance from that side, in units or %"),
];
const SIZE: &[Setting] = &[
    s("width", Len, "0", "0 fills the group, or keeps the shape of a picture"),
    s("height", Len, "0", "0 fills the group, or keeps the shape of a picture"),
];
const HUD_COMMON: &[Setting] = &[
    s("when", Cond, "", "Only shown when this is true"),
    s("pulse", Num(0., 5., 0.1), "0", "Seconds of one pulse, 0 is off"),
    s("fade", Num(0., 3., 0.05), "0.2", "Seconds to appear and disappear"),
    s("sway", Num(0., 3., 0.05), "1", "How much it follows the sway of the whole HUD"),
    s("watch", Text, "", "Values that make it flash or come back when they change"),
    s("hide_after", Num(0., 30., 0.5), "0", "Seconds without a change until it hides, 0 is never"),
    s("stay_when", Cond, "", "Doesn't hide while this is true"),
];
const FLASH: &[Setting] = &[
    s("flash_color", Color, "none", "Color right after the value changes"),
    s("flash_time", Num(0.05, 3., 0.05), "0.6", "Seconds of the flash"),
];
const COLOR: &[Setting] = &[s("color", Color, "255 255 255", "")];
const TEXT: &[Setting] = &[
    s("text", Text, "", "%health%, %ammo% and so on are replaced by values. \\n is a new line"),
    s("font", Font, "", "One of the fonts of this file"),
    s("case", CASE, "normal", ""),
    s("shadow", Bool, "0", ""),
];
const STATUS: &[Setting] = &[s("font", Font, "", "One of the fonts of this file"), s("case", CASE, "normal", ""), s("shadow", Bool, "0", "")];
const NUMBER: &[Setting] = &[
    s("value", Value, "health", "What is shown"),
    s("digits", Num(0., 6., 1.), "0", "Zeros in front up to this length"),
    s("height", Len, "32", "Height of the numbers"),
];
const BAR: &[Setting] = &[
    s("value", Value, "health", "What is shown"),
    s("max", Num(0., 500., 1.), "0", "Value of a full bar, 0 is automatic"),
    s("direction", One(&["right", "left", "up", "down"]), "right", "Where the bar grows"),
    s("segments", Num(0., 50., 1.), "0", "Number of pieces, 0 is one long bar"),
    s("gap", Num(0., 40., 0.5), "0", "Space between the pieces"),
    s("back_color", Color, "none", "Color of the empty part"),
    s("trail_color", Color, "none", "Color of what was just lost"),
    s("image", Picture, "", "Picture of the full part"),
    s("back_image", Picture, "", "Picture of the empty part"),
];
const BOX: &[Setting] = &[
    s("round", Num(0., 60., 1.), "0", "Round corners"),
    s("border", Num(0., 20., 0.5), "0", "Width of the border"),
    s("border_color", Color, "none", ""),
];
const IMAGE: &[Setting] = &[
    s("file", Picture, "", "Picture without its ending: png, tga, bmp or dds"),
    s("sprite", Text, "", "Or a sprite from sprites/hud.txt"),
    s("additive", Bool, "0", "Adds its light to the picture, black is invisible"),
];
const STATE: &[Setting] = &[
    s("color", Color, "255 40 20", ""),
    s("back_color", Color, "none", ""),
    s("border_color", Color, "none", ""),
    s("pulse", Num(0., 5., 0.1), "0", "Seconds of one pulse"),
];
const WEAPONS: &[Setting] = &[
    s("layout", One(&["slots", "list"]), "slots", "Numbered slots, or one list of everything"),
    s("direction", DOWN_ACROSS, "across", ""),
    s("always", Bool, "0", "Visible all the time, not only while choosing"),
    s("icons", Bool, "1", ""),
    s("names", Bool, "0", ""),
    s("ammo_bars", Bool, "0", ""),
    s("hide_empty_slots", Bool, "0", ""),
    s("slot_width", Num(0., 300., 1.), "44", ""),
    s("slot_height", Num(0., 300., 1.), "44", ""),
    s("weapon_width", Num(0., 500., 1.), "150", ""),
    s("weapon_height", Num(0., 300., 1.), "60", ""),
    s("spacing", Num(0., 60., 1.), "6", ""),
    s("round", Num(0., 60., 1.), "0", "Round corners"),
    s("number_font", Font, "", ""),
    s("name_font", Font, "", ""),
    s("case", CASE, "normal", ""),
    s("number_color", Color, "255 255 255", ""),
    s("color", Color, "255 255 255 190", "Weapons that aren't chosen"),
    s("active_color", Color, "255 255 255", "The chosen weapon"),
    s("empty_color", Color, "255 60 40 200", "Weapons without ammo"),
    s("box_color", Color, "0 0 0 110", ""),
    s("active_box_color", Color, "0 0 0 170", ""),
    s("bar_color", Color, "255 255 255 120", "Ammo bars"),
    s("fade", Num(0., 3., 0.05), "0.15", "Seconds to appear and disappear"),
    s("sway", Num(0., 3., 0.05), "1", ""),
    s("when", Cond, "", "Only shown when this is true"),
];
const PICKUPS: &[Setting] = &[
    s("direction", One(&["up", "down"]), "up", "Where older ones move"),
    s("max", Num(1., 16., 1.), "8", "How many at once"),
    s("names", Bool, "0", ""),
    s("height", Num(4., 200., 1.), "28", ""),
    s("padding", Num(0., 40., 1.), "0", ""),
    s("spacing", Num(0., 60., 1.), "6", ""),
    s("round", Num(0., 60., 1.), "0", "Round corners"),
    s("font", Font, "", ""),
    s("case", CASE, "normal", ""),
    s("color", Color, "255 255 255", ""),
    s("empty_color", Color, "255 60 40", ""),
    s("box_color", Color, "none", ""),
    s("sway", Num(0., 3., 0.05), "1", ""),
];
const CROSSHAIR: &[Setting] = &[
    s("style", One(&["cross", "dot", "image", "weapon"]), "cross", "\"weapon\" is the normal one of Half-Life"),
    s("size", Num(0., 200., 0.5), "8", ""),
    s("gap", Num(0., 100., 0.5), "5", "Space in the middle"),
    s("thickness", Num(0., 20., 0.5), "2", ""),
    s("dot", Bool, "0", "A dot in the middle"),
    s("spread", Num(0., 100., 1.), "0", "Opens while running"),
    s("color", Color, "255 255 255", ""),
    s("target_color", Color, "none", "Color over enemies and friends"),
    s("outline_color", Color, "none", ""),
    s("file", Picture, "", "Picture for the style \"image\""),
    s("scale", Num(0.1, 10., 0.1), "1", "Size for the style \"weapon\""),
    s("always", Bool, "0", "Also without a weapon"),
    s("when", Cond, "", "Only shown when this is true"),
];
const DAMAGE: &[Setting] = &[
    s("direction", DOWN_ACROSS, "down", ""),
    s("size", Num(4., 200., 1.), "48", ""),
    s("spacing", Num(0., 60., 1.), "6", ""),
    s("pulse", Num(0., 5., 0.1), "1.5", "Seconds of one pulse"),
    s("color", Color, "255 255 255", ""),
];
const PAIN: &[Setting] = &[
    s("arrows", Bool, "1", "Arrows that show where it came from"),
    s("size", Num(4., 300., 1.), "64", "Size of the arrows"),
    s("distance", Num(0., 384., 1.), "120", "From the middle of the screen"),
    s("color", Color, "255 40 20", ""),
    s("edge_color", Color, "none", "Glow at the side of the screen"),
    s("edge_size", Len, "25%", ""),
];
const CLASSIC: &[Setting] = &[
    s("color", Color, "255 160 0", "Color of the parts that stay from Half-Life"),
    s("low_color", Color, "255 0 0", "The same with little health"),
    s("show", Text, "", "Parts to keep: health armor ammo flashlight weapons pickups damage pain crosshair train all"),
    s("hide", Text, "", "Parts to hide"),
];
const FONT: &[Setting] = &[
    s("face", Face, "Trebuchet MS", "A font of Windows. Players need it too, so use common ones or a file"),
    s("file", Text, "", "Or a .ttf file in the folder of the mod, such as fonts/my.ttf"),
    s("size", Num(6., 200., 1.), "26", ""),
    s("weight", Num(100., 1000., 100.), "500", "400 is normal, 700 is bold"),
    s("italic", Bool, "0", ""),
    s("underline", Bool, "0", ""),
    s("spacing", Num(-10., 40., 0.5), "0", "Space between letters"),
    s("glow", Num(0., 16., 0.5), "0", ""),
    s("outline", Num(0., 4., 1.), "0", ""),
];
const HUD_ROOT: &[Setting] = &[
    s("title", Text, "", "Name of this HUD"),
    s("description", Text, "", ""),
    s("base", Text, "", "Another HUD that this one starts from"),
    s("need_suit", Bool, "1", "Hidden until the player has the suit"),
    s("sway", Num(0., 60., 1.), "0", "How far the HUD moves when you look around"),
    s("sway_speed", Num(0.5, 30., 0.5), "8", ""),
];

const WHEN: Setting = s("when", Text, "", "menu, game, singleplayer, multiplayer or nothing for always");
const ON_PAGE: Setting = s("on_page", Text, "", "Empty is the first page. \"all\" is every page, not for lists");
const MENU_COMMON: &[Setting] = &[
    WHEN,
    ON_PAGE,
    s("front", Bool, "0", "In front of the buttons"),
    s("fade", Num(0., 10., 0.1), "0", "Seconds to appear"),
    s("delay", Num(0., 20., 0.1), "0", "Seconds to wait before"),
    s("pulse", Num(0., 10., 0.1), "0", "Seconds of one pulse"),
    s("parallax", Num(-50., 50., 1.), "0", "How much it moves with the mouse"),
];
const LOOK: &[Setting] = &[
    s("font", Font, "", ""),
    s("focus_font", Font, "", "Font under the mouse"),
    s("color", Color, "255 255 255", ""),
    s("focus_color", Color, "255 255 255", "Color under the mouse"),
    s("disabled_color", Color, "none", "Color when it can't be used"),
    s("glow_color", Color, "none", "Needs a font with glow"),
    s("box_color", Color, "none", "Color behind the text"),
    s("box_focus_color", Color, "none", "The same under the mouse"),
    s("case", CASE, "normal", ""),
    s("align", One(&["left", "center", "right"]), "left", ""),
    s("shadow", Bool, "0", ""),
    s("padding", Num(0., 100., 1.), "0", "Space at the sides"),
    s("width", Len, "0", "0 fits the text"),
    s("height", Num(0., 300., 1.), "0", "0 fits the text"),
    s("focus_move", Num(-100., 100., 1.), "0", "Moves to the side under the mouse"),
    s("focus_time", Num(0., 2., 0.01), "0.15", "Seconds of that animation"),
    s("focus_marker", Text, "", "Text in front of it under the mouse, such as >"),
    s("bar_size", Num(0., 60., 1.), "0", "Width of a bar under the mouse"),
    s("bar_color", Color, "none", ""),
    s("bar_side", One(&["left", "right", "top", "bottom"]), "left", ""),
    s("image", Picture, "", "Picture of the button"),
    s("focus_image", Picture, "", "Picture under the mouse"),
];
pub const ACTIONS: &[&str] = &[
    "newgame", "load", "save", "saveload", "training", "multiplayer", "customgame", "options", "controls", "audio", "video", "gamepad", "touch", "resume",
    "disconnect", "console", "quit", "quit_now", "back",
];
const BUTTON: &[Setting] = &[
    s("action", One(ACTIONS), "", "What it does. Or use page or command"),
    s("page", Text, "", "Opens the lists with this name in on_page"),
    s("command", Text, "", "Or a console command, such as: map c1a0"),
    s("status", Text, "", "Help for the status line"),
    WHEN,
];
const LIST: &[Setting] = &[s("direction", DOWN_ACROSS, "down", ""), s("spacing", Num(-40., 100., 1.), "0", "Space between buttons"), ON_PAGE, WHEN];
const BACKGROUND: &[Setting] = &[
    s("color", Color, "0 0 0", ""),
    s("image", Picture, "", "Picture behind the menu, png, tga, bmp or dds"),
    s("image_time", Num(0.5, 60., 0.5), "8", "Seconds for each picture, with several of them"),
    s("image_fade", Num(0., 10., 0.1), "1.5", "Seconds between two pictures"),
    s("image_zoom", Num(0., 50., 1.), "0", "Slow zoom in percent"),
    s("image_parallax", Num(-50., 50., 1.), "0", "How much it moves with the mouse"),
    s("tint", Color, "none", "Color over the background"),
    s("vignette", Color, "none", "Dark corners"),
    s("grain", Num(0., 255., 1.), "0", "Film grain"),
    s("letterbox", Num(0., 300., 1.), "0", "Height of black bars"),
    s("fade", Num(0., 10., 0.1), "1", "Seconds to appear"),
    s("ingame_world", Bool, "1", "Shows the paused game behind the menu"),
    s("ingame_tint", Color, "0 0 0 128", "Color over the paused game"),
];
const MAP: &[Setting] = &[
    s("path", One(&["back_and_forth", "around", "once"]), "back_and_forth", "How the camera goes through its points"),
    s("sway", Num(0., 10., 0.05), "0", "Like a camera in a hand"),
    s("sway_speed", Num(0., 10., 0.1), "1", ""),
    s("parallax", Num(0., 20., 0.1), "0", "How much the camera follows the mouse"),
];
const POINT: &[Setting] = &[
    s("pos", Text, "0 0 0", "Type menu_camera_here in the game's console to get these numbers"),
    s("angles", Text, "0 0 0", "Up and down, left and right, roll"),
    s("fov", Num(10., 150., 1.), "75", "Small is zoomed in"),
    s("time", Num(0.1, 120., 0.5), "10", "Seconds to the next point"),
];
const GRADIENT: &[Setting] = &[s("color", Color, "0 0 0 200", ""), s("size", Len, "50%", "")];
const SUBMENUS: &[Setting] = &[
    s("font", Font, "", ""),
    s("text_buttons", Bool, "0", "Text in place of the picture buttons of Half-Life"),
    s("banners", Bool, "1", "Big pictures at the top"),
    s("dim", Color, "none", "Color over the background"),
    s("color", Color, "255 160 0", ""),
    s("focus_color", Color, "255 255 255", ""),
    s("help_color", Color, "127 127 127", ""),
    s("window_color", Color, "64 64 64", ""),
    s("field_text_color", Color, "255 160 0", ""),
    s("field_color", Color, "0 0 0 100", ""),
    s("field_border_color", Color, "80 80 80", ""),
    s("table_color", Color, "0 0 0 100", ""),
];
const SOUNDS: &[Setting] = &[
    s("move", Text, "", "Such as sound/mymod/move.wav, or none"),
    s("select", Text, "", ""),
    s("open", Text, "", ""),
    s("back", Text, "", ""),
];
const MENU_ROOT: &[Setting] = &[
    s("title", Text, "", "Name of this menu"),
    s("description", Text, "", ""),
    s("base", Text, "", "Another menu that this one starts from"),
    s("music", Text, "", "Such as media/mysong.mp3"),
    s("music_intro", Text, "", "Played once before it"),
];

/// Settings of a block. `hud` tells the two kinds of files apart
pub fn settings(hud: bool, key: &str) -> Vec<&'static Setting> {
    let parts: &[&[Setting]] = match (key.to_ascii_lowercase().as_str(), hud) {
        ("", true) => &[HUD_ROOT],
        ("", false) => &[MENU_ROOT],
        ("font", _) => &[FONT],
        ("group", true) => &[PLACE, SIZE, HUD_COMMON],
        ("text", true) => &[TEXT, COLOR, PLACE, FLASH, HUD_COMMON],
        ("number", true) => &[NUMBER, COLOR, PLACE, FLASH, HUD_COMMON],
        ("bar", true) => &[BAR, COLOR, PLACE, SIZE, FLASH, HUD_COMMON],
        ("box", true) => &[COLOR, BOX, PLACE, SIZE, HUD_COMMON],
        ("image", true) => &[IMAGE, COLOR, PLACE, SIZE, HUD_COMMON],
        ("vignette", true) => &[COLOR, PLACE, SIZE, HUD_COMMON],
        ("state", true) => &[STATE],
        ("weapons", true) => &[PLACE, WEAPONS],
        ("pickups", true) => &[PLACE, PICKUPS],
        ("crosshair", true) => &[CROSSHAIR],
        ("damage", true) => &[PLACE, DAMAGE],
        ("pain", true) => &[PAIN],
        ("classic", true) => &[CLASSIC],
        ("text", false) => &[TEXT, COLOR, PLACE, MENU_COMMON],
        ("status", false) => &[STATUS, COLOR, PLACE, MENU_COMMON],
        ("box", false) => &[COLOR, PLACE, SIZE, MENU_COMMON],
        ("image", false) => &[IMAGE_MENU, COLOR, PLACE, SIZE, MENU_COMMON],
        ("buttons", false) => &[LOOK],
        ("list", false) => &[PLACE, LIST, LOOK],
        ("button", false) => &[BUTTON, LOOK],
        ("background", false) => &[BACKGROUND],
        ("map", false) => &[MAP],
        ("point", false) => &[POINT],
        ("gradient", false) => &[GRADIENT],
        ("submenus", false) => &[SUBMENUS],
        ("sounds", false) => &[SOUNDS],
        _ => &[],
    };
    parts.iter().flat_map(|p| p.iter()).collect()
}
const IMAGE_MENU: &[Setting] = &[
    s("file", Picture, "", "Picture without its ending: png, tga, bmp or dds"),
    s("additive", Bool, "0", "Adds its light to the picture, black is invisible"),
];

/// How the text behind the name of a block is called, and how to edit it
pub fn value_of(hud: bool, key: &str) -> Option<(&'static str, Kind)> {
    Some(match key.to_ascii_lowercase().as_str() {
        "state" => ("When", Cond),
        "button" => ("Text", Text),
        "map" => ("Map", Map),
        "gradient" => ("Side", One(&["left", "right", "top", "bottom"])),
        "font" | "group" | "text" | "box" | "image" | "list" | "status" => ("Name", Text),
        "number" | "bar" | "vignette" if hud => ("Name", Text),
        _ => return None,
    })
}

/// Free names with a color or a text, with nothing else inside
pub fn free_kind(key: &str) -> Option<Kind> {
    match key.to_ascii_lowercase().as_str() {
        "palette" => Some(Color),
        "names" => Some(Text),
        _ => None,
    }
}

/// What can be added inside a block: what to call it, and how it starts
pub fn addable(hud: bool, key: &str) -> &'static [(&'static str, &'static str)] {
    const ELEMENTS: &[(&str, &str)] = &[
        ("Text", "text { text \"%health%\" anchor center }"),
        ("Bar", "bar { value health anchor center width 160 height 10 color \"255 255 255\" back_color \"0 0 0 120\" }"),
        ("Box", "box { color \"0 0 0 120\" round 6 }"),
        ("Number", "number { value health anchor center height 32 }"),
        ("Picture", "image { sprite \"item_battery\" anchor center height 40 }"),
        ("Group", "group { anchor center width 200 height 80 }"),
        ("State", "state \"health<=25\" { color \"255 40 20\" }"),
    ];
    const STATES: &[(&str, &str)] = &[("State", "state \"health<=25\" { color \"255 40 20\" }")];
    match (key.to_ascii_lowercase().as_str(), hud) {
        ("", true) => &[
            ("Group", "group \"new group\"\n{\n\tanchor center\n\twidth 200\n\theight 80\n\n\tbox { color \"0 0 0 120\" round 8 }\n}"),
            ("Text", "text \"new text\" { text \"%health%\" anchor center }"),
            ("Bar", "bar \"new bar\" { value health anchor center width 200 height 12 color \"255 255 255\" back_color \"0 0 0 120\" }"),
            ("Box", "box \"new box\" { anchor center width 200 height 80 color \"0 0 0 120\" round 8 }"),
            ("Number", "number \"new number\" { value health anchor center height 40 }"),
            ("Picture", "image \"new picture\" { sprite \"item_battery\" anchor center height 64 }"),
            ("Vignette", "vignette \"new vignette\" { color \"120 0 0 160\" when \"health<=25\" }"),
            ("Crosshair", "crosshair { style cross }"),
            ("Weapon list", "weapons { anchor top y 24 }"),
            ("Pickups", "pickups { anchor right x 30 }"),
            ("Damage icons", "damage { anchor left x 30 }"),
            ("Pain", "pain { edge_color \"200 0 0 90\" }"),
            ("Half-Life parts", "classic { color \"255 160 0\" }"),
            ("Font", "font \"new font\" { face \"Trebuchet MS\" size 26 weight 500 }"),
            ("Color names", "palette\n{\n\taccent \"255 180 40\"\n}"),
        ],
        ("group", true) => ELEMENTS,
        ("text" | "bar" | "box" | "number" | "image" | "vignette", true) => STATES,
        ("", false) => &[
            ("List of buttons", "list \"new list\"\n{\n\tanchor center\n\n\tbutton \"New game\" { action newgame }\n\tbutton \"Quit\" { action quit }\n}"),
            ("Text", "text \"new text\" { text \"%game%\" anchor center }"),
            ("Picture", "image \"new picture\" { file \"\" anchor center height 128 }"),
            ("Box", "box \"new box\" { anchor center width 300 height 100 color \"0 0 0 120\" }"),
            ("Status line", "status \"new status\" { anchor \"left bottom\" x 40 y 30 }"),
            ("Background", "background { color \"20 24 30\" }"),
            ("Look of buttons", "buttons { color \"200 205 210\" focus_color \"255 255 255\" }"),
            ("Other pages", "submenus { text_buttons 1 }"),
            ("Sounds", "sounds { move none }"),
            ("Font", "font \"new font\" { face \"Trebuchet MS\" size 26 weight 500 }"),
            ("Color names", "palette\n{\n\taccent \"255 180 40\"\n}"),
        ],
        ("list", false) => &[("Button", "button \"New button\" { action options }")],
        ("background", false) => &[
            ("Map", "map \"c1a0\"\n{\n\tpoint { pos \"0 0 0\" angles \"0 0 0\" fov 75 time 10 }\n}"),
            ("Gradient", "gradient left { color \"0 0 0 200\" size 50% }"),
        ],
        ("map", false) => &[("Camera point", "point { pos \"0 0 0\" angles \"0 0 0\" fov 75 time 10 }")],
        _ => &[],
    }
}

/// Settings of picture.txt: name, smallest, biggest, step, title, help
pub const PICTURE: &[(&str, f32, f32, f32, &str, &str)] = &[
    ("exposure", 0., 4., 0.01, "Brightness", ""),
    ("exposure_min", 0.01, 4., 0.01, "Darkest eye", "How much bright places can be darkened"),
    ("exposure_max", 0.1, 30., 0.1, "Brightest eye", "How much dark places can be brightened"),
    ("shadows", 0., 1., 0.01, "Lift shadows", "Brightens dark areas"),
    ("contrast", 0., 2., 0.01, "Contrast", ""),
    ("saturation", 0., 2., 0.01, "Saturation", "0 is black and white"),
    ("temperature", -1., 1., 0.01, "Temperature", "Cold blue to warm orange"),
    ("bloom", 0., 1., 0.01, "Glow", "Around bright things"),
    ("vignette", 0., 1., 0.01, "Dark corners", ""),
    ("grain", 0., 1., 0.01, "Film grain", ""),
    ("lens", 0., 1., 0.01, "Color fringes", "At the edges, like an old lens"),
    ("beams", 0., 5., 0.05, "Light beams", "Brightness of light in the air"),
    ("dust", 0., 20., 0.1, "Dust in the air", "More dust makes stronger beams"),
];

pub fn picture_default(key: &str) -> f32 {
    match key {
        "exposure" | "contrast" | "saturation" | "beams" | "auto_exposure" => 1.,
        "exposure_min" => 0.5,
        "exposure_max" => 8.,
        "shadows" => 0.4,
        "bloom" => 0.06,
        "vignette" => 0.25,
        "dust" => 3.,
        _ => 0.,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::style;

    #[test]
    fn templates_are_valid() {
        for hud in [true, false] {
            let keys = ["", "group", "text", "bar", "list", "background", "map"];
            for (_, t) in keys.iter().flat_map(|k| addable(hud, k)) {
                let n = style::node(t);
                let known = settings(hud, &n.key);
                for c in n.children() {
                    assert!(known.iter().any(|s| c.is(s.key)) || c.block.is_some() || free_kind(&n.key).is_some(), "{} in {}", c.key, n.key);
                }
            }
        }
    }

    /// Everything the presets use must be editable
    #[test]
    fn presets_are_known() {
        fn check(hud: bool, key: &str, nodes: &[style::Node]) {
            let known = settings(hud, key);
            for n in nodes {
                if n.block.is_some() {
                    check(hud, &n.key, n.children());
                } else if free_kind(key).is_none() && !n.is("remove") {
                    assert!(known.iter().any(|s| n.is(s.key)), "\"{}\" in \"{key}\", hud {hud}", n.key);
                }
            }
        }
        let dir = concat!(env!("CARGO_MANIFEST_DIR"), "/../engine/3rdparty/mainui/styles");
        for folder in ["huds", "menus"] {
            for e in std::fs::read_dir(format!("{dir}/{folder}")).unwrap() {
                let p = e.unwrap().path();
                if p.extension().is_some_and(|e| e == "txt") {
                    check(folder == "huds", "", &style::parse(&std::fs::read_to_string(p).unwrap()).unwrap().nodes);
                }
            }
        }
    }
}

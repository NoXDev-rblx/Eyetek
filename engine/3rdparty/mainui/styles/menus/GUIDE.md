# Making your own main menu

Every menu style is one text file in the `menus` folder of the game or mod, such as `mymod/menus/mymenu.txt`.

## Start here

1. Copy `template.txt` to `mymenu.txt`. Names can use letters, digits, `_` and `-`.
2. Open the console and type `menu_style mymenu`.
3. Type `ui_style_live 1`. Now the menu reloads each time you save the file.

Mistakes are shown in red at the top of the menu, with the line number. If the file has no buttons or doesn't exist, the game uses the classic menu.

**To make your mod use it**, create `menus/default.lst` in the folder of your mod with only the name in it, such as `mymenu`. Everyone who plays the mod gets it, and there is no setting for players to change it. Without this file the mod has the original menu.

`menu_style` in the console is only for trying: it lasts until the game is closed. `menu_style` alone lists what there is.

## How the file works

```
name value
name "value with spaces"
name { ... }
name "value" { ... }
// a comment
```

- **Sizes:** the screen is always 768 units high, and 1365 wide on a 16:9 monitor. `50%` also works for positions, widths and heights.
- **Places:** `anchor "right bottom"` picks a corner, edge or `center`. `x` and `y` are the distance from there.
- **Colors:** `"255 128 0"`, `"255 128 0 120"` (the last number is opacity), `"#ff8000"` or a palette name. `"accent 120"` is a palette color with another opacity.
- **Order matters:** write palettes and fonts above the things that use them.

## Top level

| Name | What it does |
| --- | --- |
| `title`, `description` | What it is |
| `base "hl2"` | Start from another style and change only what you write. An element with the same name replaces the old one |
| `remove "title"` | Removes a list, text, image, box or status line that came from the base |
| `palette { accent "255 176 0" }` | Names for colors |
| `music "media/x.mp3"`, `music_intro` | Looping music, and what plays once before it |
| `sounds { move "..." select "..." open "..." back "..." }` | Menu sounds, or `none` |

## Background

```
background
{
	map "c1a0"
	{
		point { pos "0 0 64" angles "0 90 0" fov 75 time 20 }
		point { pos "100 0 80" angles "5 60 0" fov 70 time 20 }
		path back_and_forth
		sway 0.5
		parallax 2
	}
	fade 2
	vignette "0 0 0 200"
}
```

| Name | What it does |
| --- | --- |
| `map "name" { }` | A live map. With several maps, one is chosen at random at every start |
| `point { }` | A camera position. `time` is the number of seconds to the next point. One point is a still camera, none is the player's view |
| `path` | `back_and_forth`, `around` or `once` |
| `sway`, `sway_speed` | Handheld movement in degrees, and its speed |
| `parallax` | How many degrees the camera follows the mouse |
| `image "menus/mymenu/a"` | A picture (png, tga, bmp, dds). Several make a slideshow |
| `image_time`, `image_fade`, `image_zoom`, `image_parallax` | Seconds per picture, crossfade seconds, slow zoom in percent, movement with the mouse |
| `color` | Plain color, seen when there is no map or picture |
| `tint`, `vignette` | Color over the whole picture, or over its edges |
| `gradient left { color size }` | Shading from the `left`, `right`, `top` or `bottom` |
| `grain`, `letterbox` | Film grain strength (0 to 255), height of the black bars |
| `fade` | Seconds to fade in from black |
| `ingame_world 0`, `ingame_tint` | Hide the paused game behind the menu, or color it |

**Finding camera points:** load the map with `map name`, turn on `sv_cheats 1` and `noclip`, fly to a good place, and type `menu_camera_here`. It prints a line to paste into `map`.

## Fonts

```
font "title" { file "menus/mymenu/font.ttf" size 64 }
font "item"  { face "Georgia" size 28 weight 700 italic 1 spacing 2 glow 6 }
```

`file` is a TrueType font shipped with your mod. `face` is a font installed on the computer, so a player may not have it. There are also `outline` and `underline`. `glow` is needed for glowing buttons.

## Buttons

`buttons { }` sets how all buttons look. A list or one button can change any of it:

| Name | What it does |
| --- | --- |
| `font`, `focus_font`, `case` | Fonts, and `upper`, `lower` or `normal` |
| `color`, `focus_color`, `disabled_color`, `glow_color` | Text colors |
| `box_color`, `box_focus_color` | Box behind the button |
| `bar_size`, `bar_color`, `bar_side` | A line that appears on the selected button |
| `image`, `focus_image` | Pictures for the button |
| `focus_move`, `focus_time`, `focus_marker` | Slide distance, animation seconds, a mark such as `">"` |
| `align`, `padding`, `width`, `height`, `shadow` | Shape |

```
list "main"
{
	anchor "left center"
	x 80
	direction down
	spacing 4

	button "New game" { action newgame status "Start here" }
	button "Extras"   { page "extras" }
	button "Arena"    { command "map crossfire" when menu }
}

list "extras"
{
	on_page "extras"
	anchor "left center"
	button "Back" { action back }
}
```

- **`direction`** is `down` or `across`.
- **`action`** is one of `newgame load save saveload training multiplayer customgame options controls audio video gamepad touch resume disconnect console quit quit_now back`.
- **`command`** runs a console command.
- **`page`** opens the lists, texts and images that have the same `on_page`. `on_page "all"` shows an image, text, box or status line on every page.
- **`when`** shows something only in some situations: `menu`, `game`, `singleplayer`, `multiplayer`, `developer`. Several words mean all of them. `resume`, `save`, `disconnect` and `console` already hide when they make no sense.

## Texts, images and boxes

```
text "title"  { text "%game%" font "title" anchor "left top" x 80 y 90 }
image "logo"  { file "menus/mymenu/logo" anchor "center top" y 60 width 400 }
box "line"    { anchor "left bottom" y 100 width 100% height 1 color "255 255 255 80" }
status "hint" { font "small" anchor "left bottom" x 80 y 40 }
```

- `status` shows the `status` text of the selected button.
- `%game%` is the name of the game, `%style%` the title of the style, `%cvar:name%` the value of a console variable. `\n` starts a new line.
- All of them can use `color`, `when`, `on_page`, `front 1` (above the buttons), `delay` and `fade` (seconds), `pulse` (seconds per pulse) and `parallax`.
- Texts and status lines also have `case` and `shadow`. Images have `additive 1`.

## Other pages

`submenus { }` makes Options, Load game and the rest match: `font`, `text_buttons 1` (text instead of the old button pictures), `banners 0`, `dim` (color over the background), `color`, `focus_color`, `help_color`, `window_color`, `field_text_color`, `field_color`, `field_border_color`, `table_color`.

The layout of these pages can't be changed yet, and backgrounds can't be video files.

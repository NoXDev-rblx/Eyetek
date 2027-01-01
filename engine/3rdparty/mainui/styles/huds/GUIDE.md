# Making your own HUD

Every HUD is one text file in the `huds` folder of the game or mod, such as `mymod/huds/myhud.txt`. It is written like a menu file (see `menus/GUIDE.md`).

## Start here

1. Copy `template.txt` to `myhud.txt`. Names can use letters, digits, `_` and `-`.
2. Open the console and type `hud_choose myhud`. `hud_choose classic` is the original one.
3. Type `hud_style_live 1`. Now the HUD reloads each time you save the file.
4. Type `hud_test health 20` to see how it looks with 20 health. This works with every value below. `hud_test` alone goes back to normal.

Mistakes are shown in red at the top of the screen, with the line number.

**To make your mod use it**, create `huds/default.lst` in the folder of your mod with only the name in it, such as `myhud`. Everyone who plays the mod gets it, and there is no setting for players to change it. Without this file the mod has the original HUD.

`hud_choose` in the console is only for trying: it lasts until the game is closed. `hud_choose` alone lists what there is.

**Your HUD replaces** the original health, armor, ammo and flashlight. The weapon list, pickups, crosshair and damage signs stay original until you write your own block for them.

## Top level

| Name | What it does |
| --- | --- |
| `title`, `description` | What it is |
| `base "hl2"` | Start from another HUD and change only what you write. An element with the same name replaces the old one |
| `remove "suit"` | Removes an element that came from the base, or `weapons`, `pickups`, `crosshair`, `damage`, `pain` |
| `palette { }`, `font "name" { }` | The same as in a menu |
| `sway 16`, `sway_speed 9` | The HUD moves this far when the player turns, and how quickly it follows |
| `need_suit 0` | Show the HUD also without the HEV suit |
| `names { weapon_mygun "My gun" }` | Names of weapons and items |
| `classic { }` | The original parts: `color`, `low_color`, `show "health"` keeps parts, `hide "train"` hides them. Parts: `health armor ammo flashlight weapons pickups damage pain crosshair train all` |

A file with only `classic { color "0 255 0" }` in it gives the original HUD another color.

## Elements

```
group "health"
{
	anchor "left bottom"
	x 40
	y 30
	width 200
	height 60
	when "health<=50"

	box  { color "0 0 0 120" round 8 }
	text { text "%health%" font "big" anchor "right center" x 10 }
	bar  { value health anchor "left bottom" width 100% height 4 }
}
```

| Element | What it is | Its own options |
| --- | --- | --- |
| `group` | Holds other elements. Their places and percentages count from the group | |
| `text` | Words and values | `text font case shadow` |
| `number` | A value in the original digits | `value digits` |
| `bar` | A bar that fills up | `value max direction segments gap back_color trail_color image back_image` |
| `box` | A rectangle | `round border border_color` |
| `image` | A picture | `file` (png, tga, bmp, dds) or `sprite`, and `additive` |
| `vignette` | Color on the edges of the screen | |

**All of them** can use `anchor x y width height color` (texts get their size from the font, numbers from `height`) and:

| Name | What it does |
| --- | --- |
| `when "suit health<=25"` | Shown only when all of this is true |
| `state "health<=25" { color "255 0 0" pulse 0.8 }` | Another look when this is true. Can also change `back_color` and `border_color`. The last one that is true wins |
| `flash_color`, `flash_time` | Another color for a moment when the value changes |
| `watch "health armor"`, `hide_after 5` | Hide this many seconds after these values last changed |
| `stay_when "health<=25"` | Don't hide while this is true |
| `fade`, `pulse`, `sway` | Seconds to appear and disappear, seconds per pulse, and how much it follows `sway` (0 stays still) |

- **Sizes:** the screen is always 768 units high. `50%` also works.
- **`direction`** of a bar is where it fills to: `right`, `left`, `up` or `down`.
- **`trail_color`** shows what was just lost.
- **`sprite`** is a name from `sprites/hud.txt`, or `weapon`, `weapon_active`, `ammo` or `ammo2` of the weapon in the hand.
- **A picture for each weapon:** `file "huds/myhud/%weapon_id%"` loads, for example, `huds/myhud/weapon_shotgun.png`.

## Values

`health max_health armor max_armor clip max_clip ammo max_ammo ammo2 max_ammo2 flashlight slot speed time`

`suit weapon uses_clip uses_ammo uses_ammo2 flashlight_on zoomed on_target selecting hurt dead train singleplayer multiplayer`

- **In a text:** `%health%`, `%health:3%` (always three digits), `%weapon%` (the name), `%cvar:name%`.
- **In a condition:** `armor` (more than 0), `!armor`, `clip=0`, `ammo!=5`, `health<=25`, `speed>200`. Don't put spaces inside one condition.
- `hurt` is 1 when the player loses health and falls to 0 within a second.
- An element that shows something the weapon doesn't have, such as the clip of a crowbar, is hidden.

## Special blocks

**`weapons { }`**, the weapon list

| Name | What it does |
| --- | --- |
| `layout` | `slots` (numbers, the chosen one opens) or `list` (all weapons) |
| `direction` | `across` or `down` |
| `always 1` | Always on the screen |
| `icons`, `names`, `ammo_bars` | What to show, 0 or 1 |
| `slot_width`, `slot_height`, `weapon_width`, `weapon_height`, `spacing`, `round` | Sizes |
| `number_font`, `name_font`, `case` | Text |
| `color`, `active_color`, `empty_color`, `box_color`, `active_box_color`, `number_color`, `bar_color` | Colors. `empty` means without ammo |
| `hide_empty_slots 1` | No numbers for slots without weapons |

**`pickups { }`**: `direction` (`up` or `down`), `max`, `names`, `font`, `case`, `height`, `spacing`, `padding`, `round`, `color`, `empty_color`, `box_color`.

**`crosshair { }`**: `style` is `cross`, `dot`, `image` or `weapon` (the original picture). `size`, `gap`, `thickness`, `dot`, `color`, `target_color` (aiming at an enemy with autoaim on), `outline_color`, `spread` (wider while running), `file`, `scale` (for `weapon`), and `always 1` for weapons without a crosshair. Scopes keep their own mark.

**`damage { }`**, the signs for fire, gas, cold and so on: `direction`, `size`, `spacing`, `pulse`, `color`.

**`pain { }`**, where the damage came from: `arrows 0` hides the arrows, `size`, `distance`, `color`, and `edge_color`, `edge_size` color the side of the screen.

`anchor`, `x` and `y` work in all of these except `crosshair` and `pain`. `when` works in `weapons` and `crosshair`.

## What stays as it is

Chat, messages, the scoreboard, kill messages and the train control keep their layout. Mods with their own `client.dll` need the code from `cl_dll/hud_styled.cpp` to use HUD files.

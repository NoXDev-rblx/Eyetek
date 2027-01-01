//! Folders of the game and of mods, and starting the game.

use crate::lines::Lines;
use std::io;
use std::path::{Path, PathBuf};
use std::process::{Child, Command};

pub struct Game {
    /// Where the exe of the game is
    pub dir: PathBuf,
    pub exe: PathBuf,
    /// The folder with Half-Life's own valve folder
    pub half_life: Option<PathBuf>,
}

fn exe_in(dir: &Path) -> Option<PathBuf> {
    ["Eyetek.exe", "xash3d.exe"].iter().map(|n| dir.join(n)).find(|p| p.is_file())
}

fn has_half_life(dir: &Path) -> bool {
    dir.join("valve/halflife.wad").is_file() || dir.join("valve/pak0.pak").is_file()
}

impl Game {
    pub fn find() -> Option<Self> {
        let own = std::env::current_exe().ok()?;
        let from_env = std::env::var_os("EYETEK_DIR").map(PathBuf::from);
        let dir = from_env.into_iter().chain(own.parent().map(Path::to_path_buf)).find(|d| exe_in(d).is_some())?;
        Some(Self::at(dir))
    }

    pub fn at(dir: PathBuf) -> Self {
        let exe = exe_in(&dir).unwrap_or_default();
        let half_life = if has_half_life(&dir) { Some(dir.clone()) } else { steam_half_life() };
        Self { dir, exe, half_life }
    }

    /// Folders next to the exe that describe a mod
    pub fn mods(&self) -> Vec<String> {
        let mut v: Vec<String> = std::fs::read_dir(&self.dir)
            .into_iter()
            .flatten()
            .flatten()
            .filter(|e| ["liblist.gam", "gameinfo.txt"].iter().any(|f| e.path().join(f).is_file()))
            .filter_map(|e| e.file_name().into_string().ok())
            .filter(|n| !n.eq_ignore_ascii_case("valve"))
            .collect();
        v.sort_by_key(|n| n.to_lowercase());
        v
    }

    /// Where files of a mod are looked for, the mod itself first
    pub fn roots(&self, name: &str) -> Vec<PathBuf> {
        let mut v = vec![self.dir.join(name), self.dir.join("valve")];
        if let Some(h) = &self.half_life {
            v.push(h.join("valve"));
        }
        v.dedup();
        v
    }

    pub fn create(&self, folder: &str, title: &str) -> Result<(), String> {
        let ok = !folder.is_empty() && folder.len() < 32 && folder.chars().all(|c| c.is_ascii_alphanumeric() || c == '_' || c == '-');
        if !ok {
            return Err("The folder name can only have letters, digits, _ and -".into());
        }
        let dir = self.dir.join(folder);
        if dir.exists() {
            return Err(format!("There is already a folder called {folder}"));
        }
        let title = if title.trim().is_empty() { folder } else { title.trim() }.replace('"', "'");
        let gam = format!(
            "// Describes the mod for the game\ngame \"{title}\"\nversion \"1.0\"\nstartmap \"c0a0\"\ntrainmap \"t0a0\"\nmpentity \"info_player_deathmatch\"\ngamedll \"dlls\\hl.dll\"\ntype \"singleplayer_only\"\n"
        );
        let io = || -> io::Result<()> {
            for d in ["huds", "menus", "maps", "models", "sound", "sprites"] {
                std::fs::create_dir_all(dir.join(d))?;
            }
            write(&dir.join("liblist.gam"), &gam)
        };
        io().map_err(|e| format!("The folder couldn't be made: {e}"))
    }

    pub fn play(&self, name: &str, map: &str, windowed: bool, software: &str) -> io::Result<Child> {
        let mut c = Command::new(&self.exe);
        c.current_dir(&self.dir).args(["-console", "-dev", "1", "-ref", software]);
        if !name.eq_ignore_ascii_case("valve") {
            c.args(["-game", name]);
        }
        if windowed {
            c.args(["-windowed", "-width", "1600", "-height", "900"]);
        }
        // the game follows the files while they are edited
        c.args(["+hud_style_live", "1", "+ui_style_live", "1", "+picture_live", "1"]);
        if !map.is_empty() {
            c.args(["+map", map]);
        }
        c.spawn()
    }
}

/// Written next to the file first, so that a crash never leaves half a file
pub fn write(path: &Path, text: &str) -> io::Result<()> {
    if let Some(d) = path.parent() {
        std::fs::create_dir_all(d)?;
    }
    let tmp = path.with_extension("devkit-tmp");
    std::fs::write(&tmp, text)?;
    std::fs::rename(&tmp, path).inspect_err(|_| {
        let _ = std::fs::remove_file(&tmp);
    })
}

/// Old files of mods are often not UTF-8
pub fn read(path: &Path) -> Option<String> {
    let b = std::fs::read(path).ok()?;
    Some(String::from_utf8(b).unwrap_or_else(|e| e.into_bytes().iter().map(|b| *b as char).collect()))
}

pub fn names(roots: &[PathBuf], folder: &str, ending: &str) -> Vec<String> {
    let mut v: Vec<String> = roots
        .iter()
        .filter_map(|r| std::fs::read_dir(r.join(folder)).ok())
        .flatten()
        .flatten()
        .filter_map(|e| e.file_name().into_string().ok())
        .filter_map(|n| {
            let (stem, e) = n.rsplit_once('.')?;
            e.eq_ignore_ascii_case(ending).then(|| stem.to_string())
        })
        .collect();
    v.sort_by_key(|n| n.to_lowercase());
    v.dedup_by(|a, b| a.eq_ignore_ascii_case(b));
    v
}

/// The style named in huds/default.lst or menus/default.lst
pub fn chosen(dir: &Path, folder: &str) -> Option<String> {
    let text = read(&dir.join(folder).join("default.lst"))?;
    let l = Lines::parse(&text);
    let (_, name, _) = l.entries().next()?;
    (!name.eq_ignore_ascii_case("classic")).then(|| name.to_string())
}

fn steam_half_life() -> Option<PathBuf> {
    use winreg::{RegKey, enums::*};
    let steam: String = RegKey::predef(HKEY_CURRENT_USER)
        .open_subkey("Software\\Valve\\Steam")
        .and_then(|k| k.get_value("SteamPath"))
        .or_else(|_| RegKey::predef(HKEY_LOCAL_MACHINE).open_subkey("SOFTWARE\\WOW6432Node\\Valve\\Steam").and_then(|k| k.get_value("InstallPath")))
        .ok()?;
    let steam = PathBuf::from(steam);
    let mut libraries = vec![steam.clone()];
    if let Some(t) = read(&steam.join("steamapps/libraryfolders.vdf")) {
        libraries.extend(t.lines().filter_map(|l| {
            let mut q = l.split('"').skip(1).step_by(2);
            (q.next()? == "path").then(|| q.next().map(|p| PathBuf::from(p.replace("\\\\", "\\"))))?
        }));
    }
    libraries.into_iter().map(|l| l.join("steamapps/common/Half-Life")).find(|d| has_half_life(d))
}

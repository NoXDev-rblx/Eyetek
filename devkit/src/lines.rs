//! Simple files with one setting on every line: picture.txt, fog.lst, skill.cfg and liblist.gam.
//! Only the lines that change are touched.

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Lines(pub Vec<String>);

/// The name, where the value starts, and where a comment starts
fn split(line: &str) -> Option<(&str, &str)> {
    let t = line.trim_start();
    if t.is_empty() || t.starts_with("//") {
        return None;
    }
    let end = t.find(char::is_whitespace).unwrap_or(t.len());
    let mut value = t[end..].trim();
    if let Some(body) = value.strip_prefix('"') {
        value = body.split('"').next().unwrap_or("");
    } else if let Some(i) = value.find("//") {
        value = value[..i].trim_end();
    }
    Some((t[..end].trim_matches('"'), value))
}

impl Lines {
    pub fn parse(text: &str) -> Self {
        Self(text.lines().map(str::to_string).collect())
    }

    pub fn text(&self) -> String {
        let mut s = self.0.join("\n");
        s.push('\n');
        s
    }

    pub fn entries(&self) -> impl Iterator<Item = (usize, &str, &str)> {
        self.0.iter().enumerate().filter_map(|(i, l)| split(l).map(|(k, v)| (i, k, v)))
    }

    /// The lines of one map in picture.txt. "default" is everything above the first map as well
    fn in_section(&self, map: &str) -> Vec<usize> {
        let mut on = map == "default";
        let mut out = vec![];
        for (i, l) in self.0.iter().enumerate() {
            if let Some((k, v)) = split(l)
                && k.eq_ignore_ascii_case("map")
            {
                on = v.eq_ignore_ascii_case(map);
            }
            if on {
                out.push(i);
            }
        }
        out
    }

    pub fn sections(&self) -> Vec<String> {
        let mut out = vec!["default".to_string()];
        for (_, k, v) in self.entries() {
            if k.eq_ignore_ascii_case("map") && !out.iter().any(|o| o.eq_ignore_ascii_case(v)) {
                out.push(v.to_string());
            }
        }
        out
    }

    pub fn get_in(&self, map: &str, key: &str) -> Option<&str> {
        let lines = self.in_section(map);
        lines.iter().rev().filter_map(|&i| split(&self.0[i])).find(|(k, _)| k.eq_ignore_ascii_case(key)).map(|(_, v)| v)
    }

    pub fn set_in(&mut self, map: &str, key: &str, value: Option<&str>) {
        let lines = self.in_section(map);
        let is_key = |l: &str| split(l).is_some_and(|(k, _)| k.eq_ignore_ascii_case(key));
        let found: Vec<usize> = lines.iter().copied().filter(|&i| is_key(&self.0[i])).collect();

        let Some(value) = value else {
            for i in found.into_iter().rev() {
                self.0.remove(i);
            }
            return;
        };
        let line = format!("{key} {value}");
        if let Some(&i) = found.last() {
            self.0[i] = line;
            return;
        }
        if lines.is_empty() {
            if self.0.last().is_some_and(|l| !l.trim().is_empty()) {
                self.0.push(String::new());
            }
            self.0.push(format!("map {map}"));
            self.0.push(line);
            return;
        }
        // below the last setting of this part, or below the comments at the top
        let last = lines.iter().rev().copied().find(|&i| split(&self.0[i]).is_some()).unwrap_or_else(|| {
            let first_map = self.0.iter().position(|l| split(l).is_some());
            first_map.unwrap_or(self.0.len()).wrapping_sub(1)
        });
        self.0.insert(last.wrapping_add(1), line);
    }

    pub fn remove_section(&mut self, map: &str) {
        for i in self.in_section(map).into_iter().rev() {
            self.0.remove(i);
        }
    }

    pub fn get(&self, key: &str) -> Option<&str> {
        self.entries().filter(|(_, k, _)| k.eq_ignore_ascii_case(key)).last().map(|(_, _, v)| v)
    }

    /// `value` is written as it is, so it brings its own quotes
    pub fn set(&mut self, key: &str, value: Option<&str>) {
        let found = self.entries().filter(|(_, k, _)| k.eq_ignore_ascii_case(key)).last().map(|(i, ..)| i);
        match (found, value) {
            (Some(i), Some(v)) => self.0[i] = format!("{key} {v}"),
            (Some(i), None) => {
                self.0.remove(i);
            }
            (None, Some(v)) => self.0.push(format!("{key} {v}")),
            (None, None) => {}
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sections() {
        let mut l = Lines::parse("// help\n//   bloom 1\n");
        l.set_in("default", "bloom", Some("0.5"));
        l.set_in("c1a0", "bloom", Some("0.9"));
        l.set_in("c1a0", "exposure", Some("2"));
        l.set_in("default", "grain", Some("0.1"));
        assert_eq!(l.text(), "// help\n//   bloom 1\nbloom 0.5\ngrain 0.1\n\nmap c1a0\nbloom 0.9\nexposure 2\n");
        assert_eq!(l.get_in("c1a0", "bloom"), Some("0.9"));
        assert_eq!(l.get_in("default", "bloom"), Some("0.5"));
        l.set_in("c1a0", "bloom", None);
        assert_eq!(l.get_in("c1a0", "bloom"), None);
        assert_eq!(l.sections(), ["default", "c1a0"]);
        l.remove_section("c1a0");
        assert_eq!(l.sections(), ["default"]);
    }

    #[test]
    fn section_before_default() {
        let mut l = Lines::parse("map c1a0\nbloom 1\n");
        l.set_in("default", "bloom", Some("0.5"));
        assert_eq!(l.get_in("default", "bloom"), Some("0.5"));
        assert_eq!(l.get_in("c1a0", "bloom"), Some("1"));
    }

    #[test]
    fn values() {
        let mut l = Lines::parse("game \"My mod\" // x\nsk_a1\t\"60\"\nb 1 2 // y");
        assert_eq!(l.get("game"), Some("My mod"));
        assert_eq!(l.get("SK_A1"), Some("60"));
        assert_eq!(l.get("b"), Some("1 2"));
        l.set("sk_a1", Some("\"70\""));
        assert_eq!(l.get("sk_a1"), Some("70"));
    }
}

//! The files of menus and HUDs: `name value { ... }` with // comments.
//! Comments, empty lines and the order stay when a file is written again.

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Node {
    /// Comments and empty lines above
    pub lead: Vec<String>,
    pub key: String,
    pub value: Option<String>,
    pub quoted: bool,
    pub block: Option<Block>,
    /// A comment at the end of the line
    pub trail: Option<String>,
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Block {
    pub nodes: Vec<Node>,
    pub one_line: bool,
    /// Comments before the closing bracket, or at the end of the file
    pub tail: Vec<String>,
}

/// Where a node is: an index in every block on the way
pub type Path = Vec<usize>;

#[derive(Clone, Debug, PartialEq)]
pub struct ParseError {
    pub line: usize,
    pub message: String,
}

enum Token {
    Open,
    Close,
    Word(String, bool),
    End,
}

struct Lexer<'a> {
    rest: &'a str,
    line: usize,
    token_line: usize,
    comments: Vec<String>,
    /// The first comment stands behind something on the same line
    trailing: Option<String>,
}

impl Lexer<'_> {
    fn next(&mut self) -> Token {
        self.comments.clear();
        self.trailing = None;
        let start = self.line;
        let mut newlines = 0;

        loop {
            let Some(c) = self.rest.chars().next() else {
                self.token_line = self.line;
                return Token::End;
            };
            if c == '\n' {
                self.line += 1;
                newlines += 1;
                if newlines > 1 && !(self.comments.is_empty() && start == 1 && self.line == 2) {
                    self.comments.push(String::new());
                }
                self.rest = &self.rest[1..];
            } else if c <= ' ' {
                self.rest = &self.rest[c.len_utf8()..];
            } else if self.rest.starts_with("//") {
                let end = self.rest.find('\n').unwrap_or(self.rest.len());
                let text = self.rest[..end].trim_end().to_string();
                self.rest = &self.rest[end..];
                if newlines == 0 && start > 0 && self.comments.is_empty() && self.trailing.is_none() && self.token_line > 0 {
                    self.trailing = Some(text);
                } else {
                    self.comments.push(text);
                    newlines = 0;
                }
            } else {
                break;
            }
        }

        self.token_line = self.line;
        match self.rest.as_bytes()[0] {
            b'{' => {
                self.rest = &self.rest[1..];
                Token::Open
            }
            b'}' => {
                self.rest = &self.rest[1..];
                Token::Close
            }
            b'"' => {
                // never longer than its line, the same as in the game
                let body = &self.rest[1..];
                let end = body.find(['"', '\n']).unwrap_or(body.len());
                let text = body[..end].replace('\r', "").replace("\\n", "\n");
                self.rest = &body[end..];
                if self.rest.starts_with('"') {
                    self.rest = &self.rest[1..];
                }
                Token::Word(text, true)
            }
            _ => {
                let end = self.rest.find(|c: char| c <= ' ' || matches!(c, '{' | '}' | '"')).unwrap_or(self.rest.len());
                let text = self.rest[..end].to_string();
                self.rest = &self.rest[end..];
                Token::Word(text, false)
            }
        }
    }
}

pub fn parse(text: &str) -> Result<Block, ParseError> {
    let text = text.strip_prefix('\u{feff}').unwrap_or(text);
    let mut lex = Lexer { rest: text, line: 1, token_line: 0, comments: vec![], trailing: None };
    parse_block(&mut lex, 0, 1)
}

fn parse_block(lex: &mut Lexer, depth: usize, open_line: usize) -> Result<Block, ParseError> {
    let error = |line, message: &str| Err(ParseError { line, message: message.into() });
    let mut block = Block::default();
    let mut token = lex.next();

    loop {
        let mut lead = std::mem::take(&mut lex.comments);
        if let Some(t) = lex.trailing.take() {
            match block.nodes.last_mut() {
                Some(n) => n.trail = Some(t),
                None => lead.insert(0, t),
            }
        }

        let (key, line) = match token {
            Token::End if depth == 0 => {
                while lead.last().is_some_and(String::is_empty) {
                    lead.pop();
                }
                block.tail = lead;
                return Ok(block);
            }
            Token::End => return error(open_line, "this { is never closed"),
            Token::Close if depth == 0 => return error(lex.token_line, "there is a } without a {"),
            Token::Close => {
                block.one_line = lex.token_line == open_line;
                lead.retain(|l| !l.is_empty());
                block.tail = lead;
                return Ok(block);
            }
            Token::Open => return error(lex.token_line, "expected a name before {"),
            Token::Word(w, _) => (w, lex.token_line),
        };

        let mut node = Node { lead, key, ..Node::default() };
        token = lex.next();
        if let Token::Word(w, quoted) = &token
            && lex.token_line == line
        {
            node.value = Some(w.clone());
            node.quoted = *quoted;
            token = lex.next();
        }

        if let Token::Open = token {
            if depth > 8 {
                return error(lex.token_line, "too many { inside each other");
            }
            // a comment between the name and the bracket
            if let Some(t) = lex.trailing.take() {
                node.trail = Some(t);
            }
            node.lead.extend(lex.comments.drain(..).filter(|c| !c.is_empty()));
            let at = lex.token_line;
            node.block = Some(parse_block(lex, depth + 1, at)?);
            token = lex.next();
        }
        block.nodes.push(node);
    }
}

fn word(s: &str, quoted: bool, out: &mut String) {
    if quoted || s.is_empty() || s.starts_with("//") || s.chars().any(|c| c <= ' ' || matches!(c, '{' | '}' | '"')) {
        out.push('"');
        out.push_str(&s.replace('"', "'").replace('\n', "\\n"));
        out.push('"');
    } else {
        out.push_str(s);
    }
}

fn write_node(n: &Node, depth: usize, out: &mut String) {
    word(&n.key, false, out);
    if let Some(v) = &n.value {
        out.push(' ');
        word(v, n.quoted, out);
    }
    let Some(b) = &n.block else { return };
    let plain = |n: &Node| n.lead.is_empty() && n.trail.is_none();
    if b.one_line && b.tail.is_empty() && b.nodes.iter().all(plain) {
        out.push_str(" { ");
        for n in &b.nodes {
            write_node(n, depth + 1, out);
            out.push(' ');
        }
        out.push('}');
        return;
    }
    if let Some(t) = &n.trail {
        out.push(' ');
        out.push_str(t);
    }
    let tabs = "\t".repeat(depth);
    out.push_str(&format!("\n{tabs}{{\n"));
    write_block(b, depth + 1, out);
    out.push_str(&format!("{tabs}}}"));
}

fn write_lines(lines: &[String], tabs: &str, out: &mut String) {
    for l in lines {
        if !l.is_empty() {
            out.push_str(tabs);
            out.push_str(l);
        }
        out.push('\n');
    }
}

fn write_block(b: &Block, depth: usize, out: &mut String) {
    let tabs = "\t".repeat(depth);
    for n in &b.nodes {
        write_lines(&n.lead, &tabs, out);
        out.push_str(&tabs);
        let before = out.len();
        write_node(n, depth, out);
        if let Some(t) = &n.trail
            && !out[before..].contains(t.as_str())
        {
            out.push(' ');
            out.push_str(t);
        }
        out.push('\n');
    }
    write_lines(&b.tail, &tabs, out);
}

pub fn write(root: &Block) -> String {
    let mut out = String::new();
    write_block(root, 0, &mut out);
    out
}

/// One node from its text, for templates
pub fn node(text: &str) -> Node {
    let mut n = parse(text).expect("template").nodes.remove(0);
    n.lead.clear();
    n
}

impl Node {
    pub fn is(&self, key: &str) -> bool {
        self.key.eq_ignore_ascii_case(key)
    }

    pub fn text(&self) -> &str {
        self.value.as_deref().unwrap_or("")
    }

    pub fn children(&self) -> &[Node] {
        self.block.as_ref().map_or(&[], |b| &b.nodes)
    }

    /// The last one counts, as in the game
    pub fn get(&self, key: &str) -> Option<&str> {
        self.children().iter().rev().find(|n| n.is(key)).map(Node::text)
    }
}

impl Block {
    pub fn at(&self, path: &[usize]) -> Option<&Node> {
        let (first, rest) = path.split_first()?;
        let n = self.nodes.get(*first)?;
        if rest.is_empty() { Some(n) } else { n.block.as_ref()?.at(rest) }
    }

    pub fn at_mut(&mut self, path: &[usize]) -> Option<&mut Node> {
        let (first, rest) = path.split_first()?;
        let n = self.nodes.get_mut(*first)?;
        if rest.is_empty() { Some(n) } else { n.block.as_mut()?.at_mut(rest) }
    }

    /// The block of a node, or the whole file for an empty path
    pub fn block_mut(&mut self, path: &[usize]) -> Option<&mut Block> {
        if path.is_empty() {
            return Some(self);
        }
        Some(self.at_mut(path)?.block.get_or_insert_with(|| Block { one_line: true, ..Block::default() }))
    }

    pub fn set(&mut self, key: &str, value: &str) {
        let quoted = value.contains(|c: char| !(c.is_ascii_alphanumeric() || matches!(c, '.' | '-' | '%' | '_')));
        if let Some(n) = self.nodes.iter_mut().rev().find(|n| n.is(key)) {
            n.value = Some(value.into());
            n.quoted |= quoted;
            return;
        }
        // before the first block inside, so that settings stay together
        let at = self.nodes.iter().rposition(|n| n.block.is_none()).map_or(0, |i| i + 1);
        self.nodes.insert(at, Node { key: key.into(), value: Some(value.into()), quoted, ..Node::default() });
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn strip(b: &Block) -> String {
        write(b)
    }

    #[test]
    fn presets_survive() {
        let dir = concat!(env!("CARGO_MANIFEST_DIR"), "/../engine/3rdparty/mainui/styles");
        let mut count = 0;
        for folder in ["huds", "menus"] {
            for e in std::fs::read_dir(format!("{dir}/{folder}")).unwrap() {
                let p = e.unwrap().path();
                if p.extension().is_none_or(|e| e != "txt") {
                    continue;
                }
                let text = std::fs::read_to_string(&p).unwrap();
                let a = parse(&text).unwrap();
                let out = strip(&a);
                assert_eq!(parse(&out).unwrap(), a, "{p:?}");
                assert_eq!(strip(&parse(&out).unwrap()), out);
                let comments = |s: &str| s.lines().filter(|l| l.contains("//")).count();
                assert_eq!(comments(&text), comments(&out), "{p:?}");
                // nothing but spaces may differ
                let squeeze = |s: &str| s.chars().filter(|c| !c.is_whitespace()).collect::<String>();
                assert_eq!(squeeze(&text), squeeze(&out), "{p:?}");
                count += 1;
            }
        }
        assert_eq!(count, 8);
    }

    #[test]
    fn errors() {
        assert_eq!(parse("a\n{\n b 1\n").unwrap_err().line, 2);
        assert_eq!(parse("a 1\n}").unwrap_err().line, 2);
        assert_eq!(parse("{").unwrap_err().line, 1);
    }

    #[test]
    fn edit() {
        let mut b = parse("// top\ngroup \"a\" { x 1 box { round 2 } } // end\n").unwrap();
        b.block_mut(&[0]).unwrap().set("y", "5");
        b.block_mut(&[0, 2]).unwrap().set("color", "1 2 3");
        assert_eq!(write(&b), "// top\ngroup \"a\" { x 1 y 5 box { round 2 color \"1 2 3\" } } // end\n");
        b.at_mut(&[0]).unwrap().value = Some("say \"hi\"\nyou".into());
        assert!(write(&b).contains("\"say 'hi'\\nyou\""));
    }
}

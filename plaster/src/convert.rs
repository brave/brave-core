// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Converts YAML plasters (`rewrite/**/*.yaml`) to `.star` files, for the
//! substitutions the prototype has vocabulary for. The YAML is read as data.
//!
//! YAML substitutions run in order, each on the previous one's output; `.star`
//! scopes all match pristine upstream. So substitutions on one class merge
//! into one `cxx.type`, and a class named by its renamed spelling is mapped
//! back to its upstream name.

use std::collections::{BTreeSet, HashMap};

use anyhow::{Result, anyhow, bail};
use serde_yaml::{Mapping, Value};

/// The rewriter keys a YAML plaster uses, and its `.star` conversion.
pub struct Converted {
    pub rewriters: BTreeSet<String>,
    pub star: Result<String>,
}

#[derive(Default)]
struct Type {
    name: String,
    comments: Vec<String>,
    rename: Option<String>,
    friend: Option<String>,
    methods: Vec<(String, String)>,
    protected: Vec<(String, String)>,
}

enum Item {
    Type(usize),
    Regex { comment: String, call: String },
}

#[derive(Default)]
struct File {
    items: Vec<Item>,
    types: Vec<Type>,
    /// Renamed spelling to upstream name.
    renamed: HashMap<String, String>,
}

impl File {
    fn upstream_name(&self, name: &str) -> String {
        self.renamed.get(name).cloned().unwrap_or_else(|| name.to_owned())
    }

    fn type_mut(&mut self, name: &str) -> &mut Type {
        let name = self.upstream_name(name);
        let index = match self.types.iter().position(|t| t.name == name) {
            Some(index) => index,
            None => {
                self.types.push(Type {
                    name,
                    ..Type::default()
                });
                self.items.push(Item::Type(self.types.len() - 1));
                self.types.len() - 1
            }
        };
        &mut self.types[index]
    }
}

/// A Starlark string literal for `text`.
fn quote(text: &str) -> String {
    let mut quoted = String::from("\"");
    for c in text.chars() {
        match c {
            '\\' => quoted.push_str("\\\\"),
            '"' => quoted.push_str("\\\""),
            '\n' => quoted.push_str("\\n"),
            '\t' => quoted.push_str("\\t"),
            c => quoted.push(c),
        }
    }
    quoted.push('"');
    quoted
}

/// A raw Starlark string literal for a pattern, when it can be one.
fn quote_pattern(pattern: &str) -> String {
    if !pattern.contains(['"', '\n']) && !pattern.ends_with('\\') {
        format!("r\"{pattern}\"")
    } else {
        quote(pattern)
    }
}

fn comment(description: &str, indent: &str) -> String {
    description
        .trim_end()
        .lines()
        .map(|line| {
            if line.trim().is_empty() {
                format!("{indent}#\n")
            } else {
                format!("{indent}# {}\n", line.trim_end())
            }
        })
        .collect()
}

/// Converts a Python `re.sub` replacement to the `regex` crate's syntax.
pub fn python_replacement(replace: &str) -> Result<String> {
    let mut out = String::new();
    let mut chars = replace.chars().peekable();
    while let Some(c) = chars.next() {
        match c {
            '$' => out.push_str("$$"),
            '\\' => match chars.next() {
                Some(d) if d.is_ascii_digit() => {
                    let mut group = d.to_string();
                    if let Some(&e) = chars.peek()
                        && e.is_ascii_digit()
                    {
                        group.push(e);
                        chars.next();
                    }
                    out.push_str(&format!("${{{group}}}"));
                }
                Some('g') => {
                    if chars.next() != Some('<') {
                        bail!("malformed \\g in replacement");
                    }
                    let name: String = chars.by_ref().take_while(|&c| c != '>').collect();
                    out.push_str(&format!("${{{name}}}"));
                }
                Some('n') => out.push('\n'),
                Some('t') => out.push('\t'),
                Some('\\') => out.push('\\'),
                Some(d) if d.is_ascii_alphabetic() => bail!("unknown escape \\{d} in replacement"),
                Some(d) => {
                    out.push('\\');
                    out.push(d);
                }
                None => out.push('\\'),
            },
            c => out.push(c),
        }
    }
    Ok(out)
}

/// Characters the `regex` crate allows escaping with a backslash.
const RUST_ESCAPABLE: &str = "\\.+*?()|[]{}^$#&-~";

/// Whether `rest`, after a `{`, makes it a repetition: `{n}`, `{n,}`, `{n,m}`.
fn is_repetition(rest: &str) -> bool {
    let Some(end) = rest.find('}') else {
        return false;
    };
    let inner = &rest[..end];
    let mut parts = inner.splitn(2, ',');
    let first = parts.next().unwrap_or("");
    !first.is_empty()
        && first.bytes().all(|b| b.is_ascii_digit())
        && parts.next().is_none_or(|second| second.bytes().all(|b| b.is_ascii_digit()))
}

/// Converts a Python `re` pattern to the `regex` crate's syntax, saying
/// whether it needs `fancy-regex`. Python takes a `{` that is not a
/// repetition literally, and any punctuation escaped; Rust takes neither.
pub fn python_pattern(pattern: &str) -> (String, bool) {
    let fancy = ["(?=", "(?!", "(?<=", "(?<!", "(?P="]
        .iter()
        .any(|p| pattern.contains(p))
        || has_backreference(pattern);
    let mut out = String::with_capacity(pattern.len());
    let mut chars = pattern.char_indices().peekable();
    while let Some((i, c)) = chars.next() {
        match c {
            '\\' => match chars.next() {
                Some((_, 'Z')) => out.push_str("\\z"),
                Some((_, d)) if d.is_ascii_punctuation() && !RUST_ESCAPABLE.contains(d) => {
                    out.push(d)
                }
                Some((_, d)) => {
                    out.push('\\');
                    out.push(d);
                }
                None => out.push('\\'),
            },
            '{' if !is_repetition(&pattern[i + 1..]) => out.push_str("\\{"),
            c => out.push(c),
        }
    }
    (out, fancy)
}

fn has_backreference(pattern: &str) -> bool {
    let bytes = pattern.as_bytes();
    let mut i = 0;
    while i + 1 < bytes.len() {
        if bytes[i] == b'\\' {
            if (b'1'..=b'9').contains(&bytes[i + 1]) {
                return true;
            }
            i += 2;
        } else {
            i += 1;
        }
    }
    false
}

fn string(value: &Value, field: &str) -> Result<String> {
    value
        .get(field)
        .and_then(Value::as_str)
        .map(str::to_owned)
        .ok_or_else(|| anyhow!("missing `{field}`"))
}

fn expect_call(count: Option<i64>) -> String {
    match count {
        None | Some(1) => String::new(),
        Some(0) => ", expect = \"1+\"".to_owned(),
        Some(n) => format!(", expect = {n}"),
    }
}

fn regex_call(pattern: &str, flags: &[String], replace: &str, count: Option<i64>) -> Result<String> {
    let (pattern, fancy) = python_pattern(pattern);
    let mut options = String::new();
    let mut prefix = String::new();
    for flag in flags {
        match flag.as_str() {
            "DOTALL" | "S" => options.push_str(", dotall = True"),
            "MULTILINE" | "M" => options.push_str(", multiline = True"),
            "IGNORECASE" | "I" => prefix.push_str("(?i)"),
            other => bail!("unsupported regex flag {other}"),
        }
    }
    if fancy {
        options.push_str(", fancy = True");
    }
    Ok(format!(
        "re.match(re.pattern({}{options}), replace = {}{})",
        quote_pattern(&format!("{prefix}{pattern}")),
        quote(&python_replacement(replace)?),
        expect_call(count)
    ))
}

fn convert_substitution(file: &mut File, item: &Mapping) -> Result<String> {
    let description = item
        .get("description")
        .and_then(Value::as_str)
        .unwrap_or("")
        .to_owned();
    let count = item.get("count").and_then(Value::as_i64);
    let (key, body) = item
        .iter()
        .find(|(k, _)| !matches!(k.as_str(), Some("description" | "count")))
        .ok_or_else(|| anyhow!("a substitution without a rewriter"))?;
    let key = key.as_str().unwrap_or_default().to_owned();
    let single = |what: &str| -> Result<()> {
        match count {
            None | Some(1) => Ok(()),
            Some(n) => bail!("{what} with count {n}"),
        }
    };
    match key.as_str() {
        "rename_class" => {
            let class = string(body, "class_name")?;
            let rename = string(body, "rename")?;
            let upstream = file.upstream_name(&class);
            let ty = file.type_mut(&class);
            if ty.rename.is_some() {
                bail!("{class} is renamed twice");
            }
            ty.rename = Some(rename.clone());
            ty.comments.push(description);
            file.renamed.insert(rename, upstream);
        }
        "make_virtual" => {
            single("make_virtual")?;
            let class = string(body, "class_name")?;
            let method = string(body, "method_name")?;
            let ty = file.type_mut(&class);
            if ty.methods.iter().any(|(m, _)| *m == method) {
                bail!("{method} is made virtual twice");
            }
            ty.methods.push((method, description));
        }
        "add_friend" => {
            let class = string(body, "class_name")?;
            let friend = match body.get("friend_type") {
                Some(Value::String(friend)) => friend.clone(),
                Some(Value::Sequence(friends)) if friends.len() == 1 => {
                    friends[0].as_str().unwrap_or_default().to_owned()
                }
                _ => bail!("add_friend with several friends"),
            };
            let ty = file.type_mut(&class);
            if ty.friend.is_some() {
                bail!("{class} has several friends");
            }
            ty.friend = Some(friend);
            ty.comments.push(description);
        }
        "add_to_protected" => {
            let class = string(body, "class_name")?;
            let code = string(body, "code")?;
            file.type_mut(&class).protected.push((code, description));
        }
        "regex" => {
            let replace = string(body, "replace")?;
            let flags: Vec<String> = body
                .get("re_flags")
                .and_then(Value::as_sequence)
                .map(|f| f.iter().filter_map(|v| v.as_str().map(str::to_owned)).collect())
                .unwrap_or_default();
            let pattern = match (body.get("pattern"), body.get("re_pattern")) {
                (Some(Value::String(literal)), None) => regex::escape(literal),
                (None, Some(Value::String(pattern))) => pattern.clone(),
                _ => bail!("regex needs one of `pattern` and `re_pattern`"),
            };
            let call = regex_call(&pattern, &flags, &replace, count)?;
            file.items.push(Item::Regex {
                comment: description,
                call,
            });
        }
        "add_after_line" | "add_before_line" => {
            let line = regex::escape(&string(body, "line")?);
            let code = string(body, "code")?.replace('$', "$$");
            let (pattern, replace) = if key == "add_after_line" {
                (format!(r"^([ \t]*{line}[ \t]*)(?:\n|\z)"), format!("${{1}}\n{code}\n"))
            } else {
                (format!(r"^([ \t]*{line}[ \t]*)$"), format!("{code}\n${{1}}"))
            };
            file.items.push(Item::Regex {
                comment: description,
                call: format!(
                    "re.match(re.pattern({}, multiline = True), replace = {}{})",
                    quote_pattern(&pattern),
                    quote(&replace),
                    expect_call(count)
                ),
            });
        }
        other => bail!("no vocabulary for `{other}` yet"),
    }
    Ok(key)
}

fn render(file: &File) -> Result<String> {
    let mut out = String::new();
    for item in &file.items {
        if !out.is_empty() {
            out.push('\n');
        }
        match item {
            Item::Regex { comment: c, call } => {
                out.push_str(&comment(c, ""));
                out.push_str(call);
                out.push('\n');
            }
            Item::Type(index) => {
                let ty = &file.types[*index];
                for c in &ty.comments {
                    out.push_str(&comment(c, ""));
                }
                // Only renamed: the class need not be defined in the file.
                if ty.methods.is_empty() && ty.protected.is_empty() && ty.friend.is_none()
                    && let Some(rename) = &ty.rename
                {
                    out.push_str(&format!("cxx.name({}, rename = {})\n", quote(&ty.name), quote(rename)));
                    continue;
                }
                out.push_str(&format!("cxx.type({},\n", quote(&ty.name)));
                for (method, c) in &ty.methods {
                    out.push_str(&comment(c, "    "));
                    out.push_str(&format!(
                        "    cxx.method({}, make_virtual = True),\n",
                        quote(method)
                    ));
                }
                if !ty.protected.is_empty() {
                    for (_, c) in &ty.protected {
                        out.push_str(&comment(c, "    "));
                    }
                    // In YAML each runs on the previous one's output and goes
                    // to the head of the section, so the last comes first.
                    let code: Vec<&str> =
                        ty.protected.iter().rev().map(|(code, _)| code.as_str()).collect();
                    out.push_str(&format!(
                        "    cxx.section(\"protected\", add_member = {}),\n",
                        quote(&code.join("\n"))
                    ));
                }
                if let Some(rename) = &ty.rename {
                    out.push_str(&format!("    rename = {},\n", quote(rename)));
                }
                if let Some(friend) = &ty.friend {
                    out.push_str(&format!("    friend = {},\n", quote(friend)));
                }
                out.push_str(")\n");
            }
        }
    }
    Ok(out)
}

/// Converts the YAML plaster `yaml`.
pub fn convert(yaml: &str) -> Converted {
    let mut rewriters = BTreeSet::new();
    let star = (|| -> Result<String> {
        let document: Value = serde_yaml::from_str(yaml)?;
        for flag in [
            "blank_macros_for_ast_parsing",
            "blank_string_adjacent_macros_for_ast_parsing",
            "blank_metadata_header_macros",
        ] {
            if document.get(flag).is_some() {
                rewriters.insert(flag.to_owned());
            }
        }
        let substitutions = document
            .get("substitutions")
            .and_then(Value::as_sequence)
            .ok_or_else(|| anyhow!("no `substitutions`"))?;
        let mut file = File::default();
        let mut failure = None;
        for item in substitutions {
            let item = item.as_mapping().ok_or_else(|| anyhow!("malformed substitution"))?;
            if let Some((key, _)) = item
                .iter()
                .find(|(k, _)| !matches!(k.as_str(), Some("description" | "count")))
            {
                rewriters.insert(key.as_str().unwrap_or_default().to_owned());
            }
            if let Err(error) = convert_substitution(&mut file, item)
                && failure.is_none()
            {
                failure = Some(error);
            }
        }
        if let Some(flag) = rewriters.iter().find(|r| r.starts_with("blank_")) {
            bail!("no support for `{flag}` yet");
        }
        if let Some(error) = failure {
            return Err(error);
        }
        render(&file)
    })();
    Converted { rewriters, star }
}

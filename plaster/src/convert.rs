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

use std::ops::Range;

use anyhow::{anyhow, bail, Result};

use crate::ast_grep::{AstGrep, Rule};
use crate::language::Language;
use serde_yaml::{Mapping, Value};

/// The rewriter keys a YAML plaster uses, and its `.star` conversion.
pub struct Converted {
    /// The rewriters the YAML plaster used, converted or not.
    pub rewriters: BTreeSet<String>,
    /// The `.star` plaster, or why the YAML plaster could not be converted.
    pub star: Result<String>,
}

#[derive(Default)]
struct Type {
    name: String,
    comments: Vec<String>,
    rename: Option<String>,
    /// Friends in the order they end up: each `add_friend` goes to the head
    /// of the section, above the earlier ones.
    friends: Vec<String>,
    drop_final: bool,
    /// Methods made virtual, their descriptions and how many overloads.
    methods: Vec<(String, String, i64)>,
    protected: Vec<(String, String)>,
    public: Vec<(String, String)>,
    /// Regexes matching only within it, and their descriptions.
    regexes: Vec<(String, String)>,
}

/// What `preempt_function_impl` inserts: code, or an early return.
enum Prologue {
    Code(String),
    ReturnIf { condition: String, value: Option<String> },
}

impl Prologue {
    fn code(&self) -> String {
        match self {
            Prologue::Code(code) => code.clone(),
            Prologue::ReturnIf { condition, value: Some(value) } => {
                format!("if ({condition}) return {value};")
            }
            Prologue::ReturnIf { condition, value: None } => format!("if ({condition}) return;"),
        }
    }
}

struct Function {
    name: String,
    comments: Vec<String>,
    prologues: Vec<Prologue>,
    /// An `after_function_impl`: its code, result variable and return type.
    then: Option<(String, Option<String>, Option<String>)>,
    /// Prologues that came after the `after_function_impl`, so outside its
    /// lambda.
    before: Vec<Prologue>,
    /// Regexes matching only within it, and their descriptions.
    regexes: Vec<(String, String)>,
}

/// Values a GN scope adds to its lists: (list, values), in order.
type Lists = Vec<(String, Vec<String>)>;

fn add_to(lists: &mut Lists, list: &str, value: &str) {
    match lists.iter_mut().find(|(name, _)| name == list) {
        Some((_, values)) => values.push(value.to_owned()),
        None => lists.push((list.to_owned(), vec![value.to_owned()])),
    }
}

#[derive(Default)]
struct GnTarget {
    template: Option<String>,
    name: String,
    kind: Option<String>,
    comments: Vec<String>,
    /// The call to declare it with instead.
    retype: Option<String>,
    /// Regexes scoped to its body, with their descriptions.
    regexes: Vec<(String, String)>,
    add: Lists,
    extend: Lists,
    /// Each condition, what it adds, and the descriptions of the
    /// substitutions adding it.
    conditions: Vec<(String, Lists, Vec<String>)>,
    /// `append_to_target`'s code, in order.
    append: Vec<String>,
    /// `insert_into_list`'s values.
    insert: Lists,
    /// `set_attribute`'s attributes and values, as Starlark.
    set: Vec<(String, String)>,
    remove: Vec<String>,
}

#[derive(Default)]
struct GnVariable {
    name: String,
    comments: Vec<String>,
    add: Vec<String>,
    subtract: Vec<String>,
    imported: bool,
}

struct Enum {
    name: String,
    comments: Vec<String>,
    entries: Vec<String>,
    last: Option<String>,
}

enum Item {
    Type(usize),
    Enum(usize),
    Function(usize),
    Includes,
    TsImports,
    GnImports,
    GnVariable(usize),
    /// The GN targets of one template, or of none.
    GnTemplate(Option<String>),
    /// Java or TypeScript scopes holding scoped regexes, from the top level.
    NestedScope(usize),
    /// A call of its own, such as a regex.
    Call {
        comment: String,
        call: String,
        /// For a regex, what it matches, to scope it by.
        pattern: Option<Pattern>,
    },
}

/// A Java or TypeScript scope regexes are scoped to, with those nested in
/// it.
struct NestedScope {
    kind: &'static str,
    name: String,
    children: Vec<NestedScope>,
    regexes: Vec<(String, String)>,
}

impl NestedScope {
    /// The scope at `path` below this one, created as needed.
    fn at(&mut self, path: &[(&'static str, String)]) -> &mut NestedScope {
        let Some(((kind, name), rest)) = path.split_first() else {
            return self;
        };
        let index = match self.children.iter().position(|c| c.kind == *kind && c.name == *name) {
            Some(index) => index,
            None => {
                self.children.push(NestedScope {
                    kind,
                    name: name.clone(),
                    children: Vec::new(),
                    regexes: Vec::new(),
                });
                self.children.len() - 1
            }
        };
        self.children[index].at(rest)
    }

    fn render(&self, indent: &str, out: &mut String) {
        out.push_str(&format!("{indent}{}({},\n", self.kind, quote(&self.name)));
        let inner = format!("{indent}    ");
        for child in &self.children {
            child.render(&inner, out);
        }
        for (c, call) in &self.regexes {
            out.push_str(&comment(c, &inner));
            out.push_str(&format!("{inner}{call},\n"));
        }
        out.push_str(&format!("{indent})"));
        if !indent.is_empty() {
            out.push(',');
        }
        out.push('\n');
    }
}

/// A regex as the converted call compiles it.
#[derive(Clone)]
struct Pattern {
    source: String,
    dotall: bool,
    multiline: bool,
    fancy: bool,
    /// The text matched and its replacement, when both are literal.
    rewrite: Option<(String, String)>,
}

impl Pattern {
    /// Where it matches in `text`, or `None` if it does not compile.
    fn ranges(&self, text: &str) -> Option<Vec<std::ops::Range<usize>>> {
        let flags = format!(
            "{}{}",
            if self.dotall { "s" } else { "" },
            if self.multiline { "m" } else { "" }
        );
        let source = if flags.is_empty() {
            self.source.clone()
        } else {
            format!("(?{flags}){}", self.source)
        };
        if self.fancy {
            let regex = fancy_regex::Regex::new(&source).ok()?;
            Some(regex.find_iter(text).filter_map(Result::ok).map(|m| m.range()).collect())
        } else {
            let regex = regex::Regex::new(&source).ok()?;
            Some(regex.find_iter(text).map(|m| m.range()).collect())
        }
    }
}

#[derive(Default)]
struct File {
    items: Vec<Item>,
    types: Vec<Type>,
    functions: Vec<Function>,
    gn_targets: Vec<GnTarget>,
    gn_variables: Vec<GnVariable>,
    gn_imports: Vec<String>,
    gn_import_comments: Vec<String>,
    /// Regexes scoped to a GN template's body, by template.
    gn_template_regexes: Vec<(String, (String, String))>,
    /// Every `add_include`'s headers, in order, and their descriptions.
    includes: Vec<String>,
    include_comments: Vec<String>,
    /// Every TypeScript `add_import`'s statements, in the order they end
    /// up in, and their descriptions.
    ts_imports: Vec<String>,
    ts_import_comments: Vec<String>,
    /// Java types holding scoped regexes, from the top level.
    nested_scopes: Vec<NestedScope>,
    /// `add_after_includes`'s code.
    after_includes: Option<String>,
    enums: Vec<Enum>,
    /// Renamed spelling to upstream name.
    renamed: HashMap<String, String>,
}

impl File {
    fn function(&mut self, name: &str) -> usize {
        if let Some(index) = self.functions.iter().position(|f| f.name == name) {
            return index;
        }
        self.functions.push(Function {
            name: name.to_owned(),
            comments: Vec::new(),
            prologues: Vec::new(),
            then: None,
            before: Vec::new(),
            regexes: Vec::new(),
        });
        self.items.push(Item::Function(self.functions.len() - 1));
        self.functions.len() - 1
    }

    fn upstream_name(&self, name: &str) -> String {
        self.renamed.get(name).cloned().unwrap_or_else(|| name.to_owned())
    }

    fn type_mut(&mut self, name: &str) -> &mut Type {
        let name = self.upstream_name(name);
        let index = match self.types.iter().position(|t| t.name == name) {
            Some(index) => index,
            None => {
                self.types.push(Type { name, ..Type::default() });
                self.items.push(Item::Type(self.types.len() - 1));
                self.types.len() - 1
            }
        };
        &mut self.types[index]
    }
}

/// `code` with the indentation all its non-blank lines share removed.
fn dedent(code: &str) -> String {
    let common = code
        .lines()
        .filter(|l| !l.trim().is_empty())
        .map(|l| l.len() - l.trim_start().len())
        .min()
        .unwrap_or(0);
    code.lines()
        .map(|l| if l.trim().is_empty() { "" } else { &l[common..] })
        .collect::<Vec<_>>()
        .join("\n")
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

/// A Starlark literal for code: a `snippet` of its lines when it has
/// several and the snippet reads back as the code, else a string.
fn code(text: &str) -> String {
    let lines = text.strip_suffix('\n').unwrap_or(text);
    let simple = text.contains('\n')
        && !text.contains("\"\"\"")
        && !text.contains('\\')
        && !text.lines().any(|l| !l.is_empty() && l.trim().is_empty());
    if simple {
        // At no indentation; `align_snippets` indents it once formatted.
        let framed = format!("\n{lines}\n");
        if crate::code::snippet(&framed) == text {
            return format!("snippet(\"\"\"{framed}\"\"\")");
        }
    }
    quote(text)
}

/// `star` with each snippet's lines indented under the line opening it, and
/// its closing quotes at that line's indentation.
fn align_snippets(star: &str) -> String {
    let mut out = Vec::new();
    let mut base: Option<String> = None;
    for line in star.split('\n') {
        match &base {
            Some(indent) if line.trim_start().starts_with("\"\"\"") => {
                out.push(format!("{indent}{}", line.trim_start()));
                base = None;
            }
            Some(indent) if line.trim().is_empty() => out.push(String::new()),
            Some(indent) => out.push(format!("{indent}    {line}")),
            None => {
                if line.ends_with("snippet(\"\"\"") {
                    base = Some(line[..line.len() - line.trim_start().len()].to_owned());
                }
                out.push(line.to_owned());
            }
        }
    }
    out.join("\n")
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
    let fancy = ["(?=", "(?!", "(?<=", "(?<!", "(?P="].iter().any(|p| pattern.contains(p))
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

fn regex_call(
    pattern: &str,
    flags: &[String],
    replace: &str,
    count: Option<i64>,
) -> Result<(String, Pattern)> {
    let (pattern, fancy) = python_pattern(pattern);
    let mut options = String::new();
    let mut prefix = String::new();
    let (mut dotall, mut multiline) = (false, false);
    for flag in flags {
        match flag.as_str() {
            "DOTALL" | "S" => {
                options.push_str(", dotall = True");
                dotall = true;
            }
            "MULTILINE" | "M" => {
                options.push_str(", multiline = True");
                multiline = true;
            }
            "IGNORECASE" | "I" => prefix.push_str("(?i)"),
            other => bail!("unsupported regex flag {other}"),
        }
    }
    if fancy {
        options.push_str(", fancy = True");
    }
    let source = format!("{prefix}{pattern}");
    let call = format!(
        "re.match(re.pattern({}{options}), replace = {}{})",
        quote_pattern(&source),
        quote(&python_replacement(replace)?),
        expect_call(count)
    );
    Ok((call, Pattern { source, dotall, multiline, fancy, rewrite: None }))
}

/// The GN target `name`, declared by `kind`, in `template`.
fn gn_target(
    file: &mut File,
    template: Option<String>,
    name: String,
    kind: Option<String>,
) -> usize {
    if !file.items.iter().any(|i| matches!(i, Item::GnTemplate(t) if *t == template)) {
        file.items.push(Item::GnTemplate(template.clone()));
    }
    // An entry naming no type means whichever call declares the target, so
    // it is the same target as one that names it.
    if let Some(index) = file.gn_targets.iter().position(|t| {
        t.template == template
            && t.name == name
            && (t.kind == kind || t.kind.is_none() || kind.is_none())
    }) {
        let target = &mut file.gn_targets[index];
        if target.kind.is_none() {
            target.kind = kind;
        }
        return index;
    }
    file.gn_targets.push(GnTarget { template, name, kind, ..GnTarget::default() });
    file.gn_targets.len() - 1
}

/// A Starlark value for one string or several.
fn one_or_list(values: &[String]) -> String {
    match values {
        [value] => quote(value),
        values => {
            let quoted: Vec<String> = values.iter().map(|v| quote(v)).collect();
            format!("[{}]", quoted.join(", "))
        }
    }
}

/// Imports `path`, for the substitution `description` describes.
fn gn_import(file: &mut File, path: &str, description: &str) {
    if file.gn_imports.is_empty() {
        file.items.push(Item::GnImports);
    }
    if !file.gn_imports.iter().any(|p| p == path) {
        file.gn_imports.push(path.to_owned());
    }
    if !file.gn_import_comments.iter().any(|c| c == description) {
        file.gn_import_comments.push(description.to_owned());
    }
}

/// `{list: value}`, with a list of values where a list has several.
fn render_lists(lists: &Lists) -> String {
    let entries: Vec<String> = lists
        .iter()
        .map(|(list, values)| match values.as_slice() {
            [value] => format!("{}: {}", quote(list), quote(value)),
            values => {
                let quoted: Vec<String> = values.iter().map(|v| quote(v)).collect();
                format!("{}: [{}]", quote(list), quoted.join(", "))
            }
        })
        .collect();
    format!("{{{}}}", entries.join(", "))
}

fn render_gn_target(target: &GnTarget, indent: &str) -> String {
    let mut out = String::new();
    for c in &target.comments {
        out.push_str(&comment(c, indent));
    }
    out.push_str(&format!("{indent}gn.target({},\n", quote(&target.name)));
    let inner = format!("{indent}    ");
    for (c, call) in &target.regexes {
        out.push_str(&comment(c, &inner));
        out.push_str(&format!("{inner}{call},\n"));
    }
    for (condition, lists, comments) in &target.conditions {
        for c in comments {
            out.push_str(&comment(c, &format!("{indent}    ")));
        }
        out.push_str(&format!(
            "{indent}    gn.condition({}, add = {}),\n",
            quote(condition),
            render_lists(lists)
        ));
    }
    if let Some(kind) = &target.kind {
        out.push_str(&format!("{indent}    type = {},\n", quote(kind)));
    }
    if !target.add.is_empty() {
        out.push_str(&format!("{indent}    add = {},\n", render_lists(&target.add)));
    }
    if !target.extend.is_empty() {
        out.push_str(&format!("{indent}    extend = {},\n", render_lists(&target.extend)));
    }
    if !target.insert.is_empty() {
        out.push_str(&format!("{indent}    insert = {},\n", render_lists(&target.insert)));
    }
    if !target.set.is_empty() {
        let entries: Vec<String> =
            target.set.iter().map(|(name, value)| format!("{}: {value}", quote(name))).collect();
        out.push_str(&format!("{indent}    set = {{{}}},\n", entries.join(", ")));
    }
    if !target.remove.is_empty() {
        out.push_str(&format!("{indent}    remove = {},\n", one_or_list(&target.remove)));
    }
    if !target.append.is_empty() {
        out.push_str(&format!("{indent}    append = {},\n", one_or_list(&target.append)));
    }
    if let Some(function) = &target.retype {
        out.push_str(&format!("{indent}    retype = {},\n", quote(function)));
    }
    out.push_str(&format!("{indent})"));
    out
}

fn convert_substitution(file: &mut File, item: &Mapping) -> Result<String> {
    let description = item.get("description").and_then(Value::as_str).unwrap_or("").to_owned();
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
            let overloads = match count {
                None => 1,
                Some(n) if n > 0 => n,
                Some(n) => bail!("make_virtual with count {n}"),
            };
            let class = string(body, "class_name")?;
            let mut method = string(body, "method_name")?;
            // A constructor or destructor named by the class's new spelling
            // is upstream's.
            if let Some(upstream) = file.renamed.get(&class) {
                if method == class {
                    method = upstream.clone();
                } else if method.strip_prefix('~') == Some(class.as_str()) {
                    method = format!("~{upstream}");
                }
            }
            let ty = file.type_mut(&class);
            if ty.methods.iter().any(|(m, _, _)| *m == method) {
                bail!("{method} is made virtual twice");
            }
            ty.methods.push((method, description, overloads));
        }
        "add_friend" => {
            let class = string(body, "class_name")?;
            let friends: Vec<String> = match body.get("friend_type") {
                Some(Value::String(friend)) => vec![friend.clone()],
                Some(Value::Sequence(friends)) => friends
                    .iter()
                    .map(|f| {
                        f.as_str().map(str::to_owned).ok_or_else(|| anyhow!("friends are strings"))
                    })
                    .collect::<Result<_>>()?,
                _ => bail!("add_friend needs `friend_type`"),
            };
            let ty = file.type_mut(&class);
            ty.friends.splice(0..0, friends);
            ty.comments.push(description);
        }
        "drop_final" => {
            single("drop_final")?;
            let class = string(body, "class_name")?;
            let ty = file.type_mut(&class);
            ty.drop_final = true;
            ty.comments.push(description);
        }
        "add_at_end_of_the_file" => {
            single("add_at_end_of_the_file")?;
            let code = string(body, "code")?.replace('$', "$$");
            // After the last line, which a missing final line break ends.
            file.items.push(Item::Call {
                comment: description,
                pattern: None,
                call: format!(
                    "re.match(re.pattern(r\"\\n?\\z\"), replace = {})",
                    quote(&format!("\n{code}\n"))
                ),
            });
        }
        "add_to_protected" => {
            single("add_to_protected")?;
            let class = string(body, "class_name")?;
            let code = string(body, "code")?;
            file.type_mut(&class).protected.push((code, description));
        }
        "add_to_public" => {
            single("add_to_public")?;
            let class = string(body, "class_name")?;
            let code = string(body, "code")?;
            file.type_mut(&class).public.push((code, description));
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
            let literal = match body.get("pattern") {
                Some(Value::String(literal)) => Some(literal.clone()),
                _ => unescaped(&pattern),
            };
            let (call, mut pattern) = regex_call(&pattern, &flags, &replace, count)?;
            if flags.is_empty() && !replace.contains('\\') {
                pattern.rewrite = literal.map(|text| (text, replace.clone()));
            }
            file.items.push(Item::Call { comment: description, call, pattern: Some(pattern) });
        }
        "add_after_line" | "add_before_line" => {
            let line = regex::escape(&string(body, "line")?);
            let code = string(body, "code")?.replace('$', "$$");
            let (pattern, replace) = if key == "add_after_line" {
                (format!(r"^([ \t]*{line}[ \t]*)(?:\n|\z)"), format!("${{1}}\n{code}\n"))
            } else {
                (format!(r"^([ \t]*{line}[ \t]*)$"), format!("{code}\n${{1}}"))
            };
            file.items.push(Item::Call {
                comment: description,
                call: format!(
                    "re.match(re.pattern({}, multiline = True), replace = {}{})",
                    quote_pattern(&pattern),
                    quote(&replace),
                    expect_call(count)
                ),
                pattern: Some(Pattern {
                    source: pattern,
                    dotall: false,
                    multiline: true,
                    fancy: false,
                    rewrite: None,
                }),
            });
        }
        "add_include" => {
            single("add_include")?;
            let headers = body
                .get("header")
                .and_then(Value::as_sequence)
                .ok_or_else(|| anyhow!("add_include needs a `header` list"))?;
            if file.includes.is_empty() {
                file.items.push(Item::Includes);
            }
            for header in headers {
                let header = header.as_str().ok_or_else(|| anyhow!("headers are strings"))?;
                file.includes.push(header.to_owned());
            }
            file.include_comments.push(description);
        }
        "add_after_includes" => {
            single("add_after_includes")?;
            if file.after_includes.is_some() {
                bail!("add_after_includes twice in one file");
            }
            if file.includes.is_empty() {
                file.items.push(Item::Includes);
            }
            file.after_includes = Some(string(body, "code")?);
            file.include_comments.push(description);
        }
        "add_enum_entries" => {
            single("add_enum_entries")?;
            let name = string(body, "enum_name")?;
            let entries = match body.get("entries") {
                Some(Value::String(entry)) => vec![entry.clone()],
                Some(Value::Sequence(entries)) => entries
                    .iter()
                    .map(|e| {
                        e.as_str().map(str::to_owned).ok_or_else(|| anyhow!("entries are strings"))
                    })
                    .collect::<Result<_>>()?,
                _ => bail!("add_enum_entries needs `entries`"),
            };
            let last = body.get("max_value").and_then(Value::as_str).map(str::to_owned);
            // Each adds after the previous one's entries, so they merge.
            if let Some(existing) = file.enums.iter_mut().find(|e| e.name == name) {
                if existing.last != last {
                    bail!("add_enum_entries for {name} with different `max_value`s");
                }
                existing.comments.push(description);
                existing.entries.extend(entries);
            } else {
                file.enums.push(Enum { name, comments: vec![description], entries, last });
                file.items.push(Item::Enum(file.enums.len() - 1));
            }
        }
        "inline_chromium_src_override" => {
            single("inline_chromium_src_override")?;
            let call = match body.get("file").and_then(Value::as_str) {
                Some(path) => format!("py.inline_chromium_src_override(file = {})", quote(path)),
                None => "py.inline_chromium_src_override()".to_owned(),
            };
            file.items.push(Item::Call { comment: description, call, pattern: None });
        }
        "add_literal_to_list" => {
            single("add_literal_to_list")?;
            let optional = |field: &str| {
                body.get(field).and_then(Value::as_str).filter(|v| !v.is_empty()).map(str::to_owned)
            };
            let list = string(body, "list_name")?;
            let literal = string(body, "literal")?;
            let index =
                gn_target(file, optional("template"), string(body, "target")?, optional("type"));
            let target = &mut file.gn_targets[index];
            match (optional("conditional"), body.get("assume_defined").and_then(Value::as_bool)) {
                (Some(_), Some(true)) => {
                    bail!("add_literal_to_list with both conditional and assume_defined")
                }
                // The condition's own call carries the description.
                (Some(condition), _) => {
                    match target.conditions.iter_mut().find(|(c, _, _)| *c == condition) {
                        Some((_, lists, comments)) => {
                            add_to(lists, &list, &literal);
                            comments.push(description.clone());
                        }
                        None => {
                            let mut lists = Lists::new();
                            add_to(&mut lists, &list, &literal);
                            target.conditions.push((condition, lists, vec![description.clone()]));
                        }
                    }
                }
                (None, Some(true)) => {
                    add_to(&mut target.extend, &list, &literal);
                    target.comments.push(description.clone());
                }
                (None, _) => {
                    add_to(&mut target.add, &list, &literal);
                    target.comments.push(description.clone());
                }
            }
            if let Some(import) = optional("import") {
                gn_import(file, &import, &description);
            }
        }
        "insert_into_list" => {
            single("insert_into_list")?;
            let optional = |field: &str| {
                body.get(field).and_then(Value::as_str).filter(|v| !v.is_empty()).map(str::to_owned)
            };
            let list = string(body, "list_name")?;
            // `values` is a list, or a single value.
            let values: Vec<String> = match body.get("values") {
                Some(Value::String(value)) => vec![value.clone()],
                Some(Value::Sequence(values)) => values
                    .iter()
                    .map(|v| {
                        v.as_str().map(str::to_owned).ok_or_else(|| anyhow!("values are strings"))
                    })
                    .collect::<Result<_>>()?,
                _ => bail!("insert_into_list needs `values`"),
            };
            let index =
                gn_target(file, optional("template"), string(body, "target")?, optional("type"));
            let target = &mut file.gn_targets[index];
            target.comments.push(description);
            for value in &values {
                add_to(&mut target.insert, &list, value);
            }
        }
        "set_attribute" | "remove_attribute" => {
            single(&key)?;
            let optional = |field: &str| {
                body.get(field).and_then(Value::as_str).filter(|v| !v.is_empty()).map(str::to_owned)
            };
            let index =
                gn_target(file, optional("template"), string(body, "target")?, optional("type"));
            let target = &mut file.gn_targets[index];
            target.comments.push(description);
            let attribute = string(body, "attribute")?;
            if key == "remove_attribute" {
                target.remove.push(attribute);
                return Ok(key);
            }
            // `gn edit set`: `name:list` sets a list; a single value is a
            // bool or an int if it reads as one, else a string.
            let scalar = |text: &str| match text {
                "true" => "True".to_owned(),
                "false" => "False".to_owned(),
                text if text.parse::<i64>().is_ok() => text.to_owned(),
                text => quote(text),
            };
            let value = string(body, "value")?;
            let (name, starlark) = match attribute.split_once(':') {
                Some((name, "list")) => (name.to_owned(), format!("[{}]", quote(&value))),
                Some((_, other)) => bail!("set_attribute of kind `{other}`"),
                None => (attribute.clone(), scalar(&value)),
            };
            target.set.push((name, starlark));
        }
        "append_to_target" => {
            single("append_to_target")?;
            let optional = |field: &str| {
                body.get(field).and_then(Value::as_str).filter(|v| !v.is_empty()).map(str::to_owned)
            };
            let index =
                gn_target(file, optional("template"), string(body, "target")?, optional("type"));
            let target = &mut file.gn_targets[index];
            target.comments.push(description);
            target.append.push(dedent(&string(body, "code")?));
        }
        "add_literal_to_variable" | "subtract_literal_from_variable" => {
            single(&key)?;
            let name = string(body, "variable")?;
            let literal = string(body, "literal")?;
            let imported = body.get("assume_defined").and_then(Value::as_bool) == Some(true);
            let index = match file.gn_variables.iter().position(|v| v.name == name) {
                Some(index) => index,
                None => {
                    file.gn_variables.push(GnVariable { name, ..GnVariable::default() });
                    file.items.push(Item::GnVariable(file.gn_variables.len() - 1));
                    file.gn_variables.len() - 1
                }
            };
            let variable = &mut file.gn_variables[index];
            variable.comments.push(description.clone());
            variable.imported |= imported;
            if key == "add_literal_to_variable" {
                variable.add.push(literal);
            } else {
                variable.subtract.push(literal);
            }
            if let Some(import) = body.get("import").and_then(Value::as_str) {
                gn_import(file, import, &description);
            }
        }
        // TypeScript's `add_import` takes an `entry`.
        "add_import" if body.get("entry").is_some() => {
            single("add_import")?;
            let entries: Vec<String> = match body.get("entry") {
                Some(Value::String(entry)) => vec![entry.clone()],
                Some(Value::Sequence(entries)) => entries
                    .iter()
                    .map(|e| {
                        e.as_str().map(str::to_owned).ok_or_else(|| anyhow!("entries are strings"))
                    })
                    .collect::<Result<_>>()?,
                _ => bail!("add_import needs `entry`"),
            };
            if file.ts_imports.is_empty() {
                file.items.push(Item::TsImports);
            }
            // Each goes above the file's first statement, so above the
            // previous one's imports.
            file.ts_imports.splice(0..0, entries);
            file.ts_import_comments.push(description);
        }
        "set_blink_runtime_enabled_feature_state" => {
            single("set_blink_runtime_enabled_feature_state")?;
            file.items.push(Item::Call {
                comment: description,
                pattern: None,
                call: format!(
                    "json5.entry({}, set_runtime_feature_state = {})",
                    quote(&string(body, "feature_name")?),
                    quote(&string(body, "value")?)
                ),
            });
        }
        "drop_custom_element_registration" => {
            single("drop_custom_element_registration")?;
            file.items.push(Item::Call {
                comment: description,
                pattern: None,
                call: format!(
                    "ts.call(\"customElements.define\", where_arg = {}, remove = True)",
                    quote(&string(body, "class_name")?)
                ),
            });
        }
        "add_import" => {
            single("add_import")?;
            gn_import(file, &string(body, "import")?, &description);
        }
        "set_feature_flag_default_state" => {
            // A count is the number of definitions, one per `#if` branch.
            let expect = match count {
                None | Some(1) => String::new(),
                Some(n) if n > 1 => format!(", expect = {n}"),
                Some(n) => bail!("set_feature_flag_default_state with count {n}"),
            };
            file.items.push(Item::Call {
                comment: description,
                pattern: None,
                call: format!(
                    "cxx.feature({}, set_default = {}{expect})",
                    quote(&string(body, "feature_name")?),
                    quote(&string(body, "value")?)
                ),
            });
        }
        "after_function_impl" => {
            single("after_function_impl")?;
            let name = string(body, "function_name")?;
            let optional = |field: &str| {
                body.get(field).and_then(Value::as_str).filter(|v| !v.is_empty()).map(str::to_owned)
            };
            let then = (
                dedent(&string(body, "code")?),
                optional("result_var"),
                optional("lambda_return_type"),
            );
            let index = file.function(&name);
            let function = &mut file.functions[index];
            if function.then.is_some() {
                bail!("{name} has several after_function_impl");
            }
            function.comments.push(description);
            function.then = Some(then);
        }
        "preempt_function_impl" => {
            single("preempt_function_impl")?;
            let name = string(body, "function_name")?;
            let prologue = match (body.get("code"), body.get("return_if")) {
                // Indentation comes from upstream, so the author's own,
                // compensating for a fixed indent, is dropped.
                (Some(Value::String(code)), None) => Prologue::Code(dedent(code)),
                (None, Some(Value::String(condition))) => Prologue::ReturnIf {
                    condition: condition.clone(),
                    value: body
                        .get("return_value")
                        .and_then(Value::as_str)
                        .filter(|v| !v.is_empty())
                        .map(str::to_owned),
                },
                _ => bail!("preempt_function_impl needs one of `code` and `return_if`"),
            };
            let index = file.function(&name);
            let function = &mut file.functions[index];
            function.comments.push(description);
            // After an `after_function_impl`, YAML inserts it ahead of the
            // lambda; before one, inside it.
            if function.then.is_some() {
                function.before.push(prologue);
            } else {
                function.prologues.push(prologue);
            }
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
            Item::NestedScope(index) => file.nested_scopes[*index].render("", &mut out),
            Item::Call { comment: c, call, .. } => {
                out.push_str(&comment(c, ""));
                out.push_str(call);
                out.push('\n');
            }
            Item::GnVariable(index) => {
                let variable = &file.gn_variables[*index];
                for c in &variable.comments {
                    out.push_str(&comment(c, ""));
                }
                let mut arguments = vec![quote(&variable.name)];
                if !variable.add.is_empty() {
                    arguments.push(format!("add = {}", one_or_list(&variable.add)));
                }
                if !variable.subtract.is_empty() {
                    arguments.push(format!("subtract = {}", one_or_list(&variable.subtract)));
                }
                if variable.imported {
                    arguments.push("imported = True".to_owned());
                }
                out.push_str(&format!("gn.variable({})\n", arguments.join(", ")));
            }
            Item::GnImports => {
                for c in &file.gn_import_comments {
                    out.push_str(&comment(c, ""));
                }
                // YAML places each import above the previous one, so its
                // result lists them in reverse.
                let paths: Vec<String> = file.gn_imports.iter().rev().map(|p| quote(p)).collect();
                out.push_str(&format!("gn.imports(add = [{}])\n", paths.join(", ")));
            }
            Item::GnTemplate(template) => {
                let targets: Vec<&GnTarget> =
                    file.gn_targets.iter().filter(|t| t.template == *template).collect();
                match template {
                    None => {
                        let rendered: Vec<String> =
                            targets.iter().map(|t| render_gn_target(t, "")).collect();
                        out.push_str(&rendered.join("\n\n"));
                        out.push('\n');
                    }
                    Some(name) => {
                        out.push_str(&format!("gn.template({},\n", quote(name)));
                        let regexes = file.gn_template_regexes.iter().filter(|(t, _)| t == name);
                        for (_, (c, call)) in regexes {
                            out.push_str(&comment(c, "    "));
                            out.push_str(&format!("    {call},\n"));
                        }
                        for target in targets {
                            out.push_str(&render_gn_target(target, "    "));
                            out.push_str(",\n");
                        }
                        out.push_str(")\n");
                    }
                }
            }
            Item::Includes => {
                for c in &file.include_comments {
                    out.push_str(&comment(c, ""));
                }
                let mut arguments = Vec::new();
                if !file.includes.is_empty() {
                    let headers: Vec<String> = file.includes.iter().map(|h| quote(h)).collect();
                    arguments.push(format!("add = [{}]", headers.join(", ")));
                }
                if let Some(code) = &file.after_includes {
                    arguments.push(format!("after = {}", self::code(code)));
                }
                out.push_str(&format!("cxx.includes({})\n", arguments.join(", ")));
            }
            Item::TsImports => {
                for c in &file.ts_import_comments {
                    out.push_str(&comment(c, ""));
                }
                out.push_str(&format!("ts.imports(add = {})\n", one_or_list(&file.ts_imports)));
            }
            Item::Enum(index) => {
                let entry = &file.enums[*index];
                for c in &entry.comments {
                    out.push_str(&comment(c, ""));
                }
                let mut arguments = vec![
                    quote(&entry.name),
                    format!("add_entries = {}", one_or_list(&entry.entries)),
                ];
                if let Some(last) = &entry.last {
                    arguments.push(format!("last = {}", quote(last)));
                }
                out.push_str(&format!("cxx.enum({})\n", arguments.join(", ")));
            }
            Item::Function(index) => {
                let function = &file.functions[*index];
                for c in &function.comments {
                    out.push_str(&comment(c, ""));
                }
                let mut actions = Vec::new();
                match function.prologues.as_slice() {
                    [] => {}
                    // In YAML each runs on the previous one's output and goes
                    // to the top of the body, so the last comes first.
                    prologues => {
                        let code: Vec<String> =
                            prologues.iter().rev().map(Prologue::code).collect();
                        actions.push(format!("prepend = {}", self::code(&code.join("\n"))));
                    }
                }
                if !function.before.is_empty() {
                    let code: Vec<String> =
                        function.before.iter().rev().map(Prologue::code).collect();
                    actions.push(format!("before = {}", self::code(&code.join("\n"))));
                }
                if let Some((code, result_var, return_type)) = &function.then {
                    actions.push(format!("then = {}", self::code(code)));
                    if let Some(var) = result_var {
                        actions.push(format!("result_var = {}", quote(var)));
                    }
                    if let Some(ty) = return_type {
                        actions.push(format!("return_type = {}", quote(ty)));
                    }
                }
                if function.regexes.is_empty() {
                    out.push_str(&format!(
                        "cxx.function({}, {})\n",
                        quote(&function.name),
                        actions.join(", ")
                    ));
                } else {
                    out.push_str(&format!("cxx.function({},\n", quote(&function.name)));
                    for (c, call) in &function.regexes {
                        out.push_str(&comment(c, "    "));
                        out.push_str(&format!("    {call},\n"));
                    }
                    for action in &actions {
                        out.push_str(&format!("    {action},\n"));
                    }
                    out.push_str(")\n");
                }
            }
            Item::Type(index) => {
                let ty = &file.types[*index];
                for c in &ty.comments {
                    out.push_str(&comment(c, ""));
                }
                // Only renamed: the class need not be defined in the file.
                if ty.methods.is_empty()
                    && ty.protected.is_empty()
                    && ty.public.is_empty()
                    && ty.friends.is_empty()
                    && ty.regexes.is_empty()
                    && !ty.drop_final
                    && let Some(rename) = &ty.rename
                {
                    out.push_str(&format!(
                        "cxx.name({}, rename = {})\n",
                        quote(&ty.name),
                        quote(rename)
                    ));
                    continue;
                }
                out.push_str(&format!("cxx.type({},\n", quote(&ty.name)));
                for (method, c, overloads) in &ty.methods {
                    out.push_str(&comment(c, "    "));
                    let expect = match overloads {
                        1 => String::new(),
                        n => format!(", expect = {n}"),
                    };
                    out.push_str(&format!(
                        "    cxx.method({}, make_virtual = True{expect}),\n",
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
                        "    cxx.section(\"protected\", prepend = {}),\n",
                        self::code(&code.join("\n"))
                    ));
                }
                if !ty.public.is_empty() {
                    for (_, c) in &ty.public {
                        out.push_str(&comment(c, "    "));
                    }
                    // Each appends after the previous one, so they keep order,
                    // and each is placed as its own block.
                    let append = match ty.public.as_slice() {
                        [(code, _)] => self::code(code),
                        blocks => {
                            let quoted: Vec<String> =
                                blocks.iter().map(|(code, _)| self::code(code)).collect();
                            format!("[{}]", quoted.join(", "))
                        }
                    };
                    out.push_str(&format!("    cxx.section(\"public\", append = {append}),\n"));
                }
                for (c, call) in &ty.regexes {
                    out.push_str(&comment(c, "    "));
                    out.push_str(&format!("    {call},\n"));
                }
                if let Some(rename) = &ty.rename {
                    out.push_str(&format!("    rename = {},\n", quote(rename)));
                }
                if !ty.friends.is_empty() {
                    out.push_str(&format!("    friend = {},\n", one_or_list(&ty.friends)));
                }
                if ty.drop_final {
                    out.push_str("    drop_final = True,\n");
                }
                out.push_str(")\n");
            }
        }
    }
    Ok(out)
}

/// The upstream file a plaster converts for, to scope its regexes by.
pub struct Upstream<'a> {
    /// The upstream file, as the rewrite tree names it.
    pub file: &'a str,
    /// Its pristine text.
    pub source: &'a str,
    /// The ast-grep to read it with.
    pub ast_grep: &'a AstGrep,
}

/// A definition a regex may be scoped to: the names its scope matches it
/// by, the one it is declared as, and its span.
struct Definition {
    names: Vec<String>,
    name: String,
    range: Range<usize>,
}

/// The functions and types in a C++ source a regex may be scoped to.
fn definitions(upstream: &Upstream) -> Result<(Vec<Definition>, Vec<Definition>)> {
    let rules = [
        Rule::new("functions", serde_json::json!({"kind": "function_definition"})),
        // As `cxx.function` matches a definition: by any of its declarators.
        Rule::new(
            "declarators",
            serde_json::json!({
                "kind": "function_declarator",
                "inside": {"kind": "function_definition", "stopBy": "end"},
                "all": [{"has": {"field": "declarator", "pattern": "$NAME"}}],
            }),
        ),
        Rule::new(
            "types",
            serde_json::json!({
                "any": [{"kind": "class_specifier"}, {"kind": "struct_specifier"}],
                "all": [
                    {"has": {"field": "name", "pattern": "$NAME"}},
                    {"has": {"field": "body", "kind": "field_declaration_list"}},
                ],
            }),
        ),
    ];
    let found = upstream.ast_grep.scan(
        Language::Cxx,
        &rules,
        &Language::Cxx.parse_text(upstream.source),
    )?;
    let text = |r: &Range<usize>| upstream.source[r.clone()].to_owned();
    let declarators: Vec<(String, Range<usize>)> =
        found["declarators"].iter().map(|m| (text(&m.captures["NAME"]), m.range.clone())).collect();
    let functions = found["functions"]
        .iter()
        .filter_map(|m| {
            let mut inner: Vec<&(String, Range<usize>)> = declarators
                .iter()
                .filter(|(_, r)| m.range.start <= r.start && r.end <= m.range.end)
                .collect();
            inner.sort_by_key(|(_, r)| r.start);
            // The first is the definition's own; those after it are in its
            // parameters or body.
            let name = inner.first()?.0.clone();
            Some(Definition {
                names: inner.iter().map(|(n, _)| n.clone()).collect(),
                name,
                range: m.range.clone(),
            })
        })
        .collect();
    let types = found["types"]
        .iter()
        .map(|m| {
            let name = text(&m.captures["NAME"]);
            Definition { names: vec![name.clone()], name, range: m.range.clone() }
        })
        .collect();
    Ok((functions, types))
}

/// The innermost of `definitions` holding every one of `ranges`, if its
/// scope would bind it alone and `pattern` matches it there as it does in
/// the whole file.
fn holding(
    source: &str,
    definitions: &[Definition],
    pattern: &Pattern,
    ranges: &[Range<usize>],
) -> Option<String> {
    let held = definitions
        .iter()
        .filter(|d| ranges.iter().all(|r| d.range.start <= r.start && r.end <= d.range.end))
        .min_by_key(|d| d.range.end - d.range.start)?;
    let binds = definitions.iter().filter(|d| d.names.contains(&held.name)).count() == 1;
    let start = held.range.start;
    let within: Vec<Range<usize>> = pattern
        .ranges(&source[held.range.clone()])
        .unwrap_or_default()
        .into_iter()
        .map(|r| start + r.start..start + r.end)
        .collect();
    (binds && within == ranges).then(|| held.name.clone())
}

/// A Java or TypeScript definition a regex may be scoped to: its path of
/// scopes from the top level, and its span.
struct NestedDefinition {
    path: Vec<(&'static str, String)>,
    range: Range<usize>,
}

/// The Java types and methods `java.type` and `java.method` bind alone:
/// types declared at the top level or in a type, methods declared in a
/// type, each named once among its siblings.
fn java_definitions(upstream: &Upstream) -> Result<Vec<NestedDefinition>> {
    let declarations = serde_json::json!({"any": [
        {"kind": "class_declaration"},
        {"kind": "interface_declaration"},
        {"kind": "enum_declaration"},
        {"kind": "record_declaration"},
        {"kind": "annotation_type_declaration"},
    ]});
    let body = serde_json::json!({"any": [
        {"kind": "class_body", "inside": declarations},
        {"kind": "interface_body", "inside": declarations},
        {"kind": "enum_body_declarations", "inside": {"kind": "enum_body", "inside": declarations}},
    ]});
    let mut types = declarations.clone();
    types["all"] = serde_json::json!([
        {"has": {"field": "name", "pattern": "$NAME"}},
        {"any": [{"inside": {"kind": "program"}}, {"inside": body}]},
    ]);
    let rules = [
        Rule::new("types", types),
        Rule::new(
            "methods",
            serde_json::json!({
                "kind": "method_declaration",
                "inside": body,
                "all": [{"has": {"field": "name", "pattern": "$NAME"}}],
            }),
        ),
    ];
    let found = upstream.ast_grep.scan(Language::Java, &rules, upstream.source)?;
    let named = |rule: &str| named_matches(upstream.source, &found[rule]);
    Ok(nested_definitions("java.type", &named("types"), &[("java.method", named("methods"))]))
}

/// Definitions by name, with their spans.
type Named = Vec<(String, Range<usize>)>;

/// Each match's `$NAME`, with its span.
fn named_matches(source: &str, found: &[crate::ast_grep::Match]) -> Named {
    found.iter().map(|m| (source[m.captures["NAME"].clone()].to_owned(), m.range.clone())).collect()
}

/// The definitions a scope binds alone: the types, and the members of
/// each kind, named once among their siblings, with the path of types
/// holding each.
fn nested_definitions(
    type_kind: &'static str,
    types: &[(String, Range<usize>)],
    members: &[(&'static str, Named)],
) -> Vec<NestedDefinition> {
    // The types holding a span, outermost first.
    let owners = |range: &Range<usize>| -> Vec<&(String, Range<usize>)> {
        let mut owners: Vec<_> = types
            .iter()
            .filter(|(_, t)| t.start <= range.start && range.end <= t.end && *t != *range)
            .collect();
        owners.sort_by_key(|(_, t)| t.start);
        owners
    };
    let mut definitions = Vec::new();
    let mut add = |kind: &'static str,
                   name: &str,
                   range: &Range<usize>,
                   siblings: &[(String, Range<usize>)]| {
        let chain = owners(range);
        let parent = chain.last().map(|(_, r)| r.clone());
        // Named once among those declared in the same type.
        let twins = siblings
            .iter()
            .filter(|(n, r)| n == name && owners(r).last().map(|(_, o)| o.clone()) == parent)
            .count();
        if twins == 1 && chain.iter().all(|(n, _)| !n.is_empty()) {
            let mut path: Vec<(&'static str, String)> =
                chain.iter().map(|(n, _)| (type_kind, n.clone())).collect();
            path.push((kind, name.to_owned()));
            definitions.push(NestedDefinition { path, range: range.clone() });
        }
    };
    for (name, range) in types {
        add(type_kind, name, range, types);
    }
    for (kind, named) in members {
        for (name, range) in named {
            add(kind, name, range, named);
        }
    }
    definitions
}

/// The TypeScript classes, their methods and the functions `ts.type`,
/// `ts.method` and `ts.function` bind alone: classes and functions at the
/// top level, exported or not, and methods named once in their class.
fn ts_definitions(upstream: &Upstream) -> Result<Vec<NestedDefinition>> {
    let top = serde_json::json!({"any": [
        {"inside": {"kind": "program"}},
        {"inside": {"kind": "export_statement", "inside": {"kind": "program"}}},
    ]});
    let classes = serde_json::json!({"any": [
        {"kind": "class_declaration"},
        {"kind": "abstract_class_declaration"},
    ]});
    let name = serde_json::json!({"has": {"field": "name", "pattern": "$NAME"}});
    let mut types = classes.clone();
    types["all"] = serde_json::json!([name, top]);
    let mut owner = classes;
    owner["all"] = serde_json::json!([top]);
    let rules = [
        Rule::new("types", types),
        Rule::new(
            "methods",
            serde_json::json!({
                "kind": "method_definition",
                "inside": {"kind": "class_body", "inside": owner},
                "all": [name],
            }),
        ),
        Rule::new(
            "functions",
            serde_json::json!({"kind": "function_declaration", "all": [name, top]}),
        ),
    ];
    let found = upstream.ast_grep.scan(Language::TypeScript, &rules, upstream.source)?;
    let named = |rule: &str| named_matches(upstream.source, &found[rule]);
    Ok(nested_definitions(
        "ts.type",
        &named("types"),
        &[("ts.method", named("methods")), ("ts.function", named("functions"))],
    ))
}

/// The Python classes, their methods and the functions `py.type`,
/// `py.method` and `py.function` bind alone: classes at the top level or
/// in a class, functions at the top level, and methods named once in their
/// class, decorated or not.
fn py_definitions(upstream: &Upstream) -> Result<Vec<NestedDefinition>> {
    let top = serde_json::json!({"any": [
        {"inside": {"kind": "module"}},
        {"inside": {"kind": "decorated_definition", "inside": {"kind": "module"}}},
    ]});
    let in_class = serde_json::json!({"any": [
        {"inside": {"kind": "block", "inside": {"kind": "class_definition"}}},
        {"inside": {"kind": "decorated_definition", "inside": {"kind": "block", "inside": {"kind": "class_definition"}}}},
    ]});
    let name = serde_json::json!({"has": {"field": "name", "pattern": "$NAME"}});
    let rules = [
        Rule::new(
            "types",
            serde_json::json!({"kind": "class_definition", "all": [name, {"any": [top, in_class]}]}),
        ),
        Rule::new(
            "methods",
            serde_json::json!({"kind": "function_definition", "all": [name, in_class]}),
        ),
        Rule::new(
            "functions",
            serde_json::json!({"kind": "function_definition", "all": [name, top]}),
        ),
    ];
    let found = upstream.ast_grep.scan(Language::Python, &rules, upstream.source)?;
    let named = |rule: &str| named_matches(upstream.source, &found[rule]);
    Ok(nested_definitions(
        "py.type",
        &named("types"),
        &[("py.method", named("methods")), ("py.function", named("functions"))],
    ))
}

/// `pattern`, a regex, as the text it matches, if it matches only that.
fn unescaped(pattern: &str) -> Option<String> {
    let mut text = String::new();
    let mut chars = pattern.chars();
    while let Some(c) = chars.next() {
        match c {
            '\\' => match chars.next()? {
                c if c.is_ascii_alphanumeric() => return None,
                c => text.push(c),
            },
            '.' | '^' | '$' | '*' | '+' | '?' | '(' | ')' | '[' | ']' | '{' | '}' | '|' => {
                return None
            }
            c => text.push(c),
        }
    }
    Some(text)
}

/// A GN target or template body: what declares it, and its span.
struct GnBody {
    function: String,
    name: String,
    template: Option<String>,
    range: Range<usize>,
}

/// The target and template bodies in a GN file, each with the template it
/// is declared in.
fn gn_bodies(upstream: &Upstream) -> Result<Vec<GnBody>> {
    static CALL: std::sync::LazyLock<regex::Regex> = std::sync::LazyLock::new(|| {
        regex::Regex::new(r#"(\w+)\s*\(\s*("[^"\n]*"|\w+)\s*\)\s*$"#).expect("valid")
    });
    let rules = [Rule::new(
        "bodies",
        serde_json::json!({"kind": "block", "inside": {"kind": "primary_expression"}}),
    )];
    let found = upstream.ast_grep.scan(Language::Gn, &rules, upstream.source)?;
    let mut bodies: Vec<GnBody> = found["bodies"]
        .iter()
        .filter_map(|m| {
            let head = &upstream.source[m.range.start.saturating_sub(300)..m.range.start];
            let call = CALL.captures(head)?;
            Some(GnBody {
                function: call[1].to_owned(),
                name: call[2].trim_matches('"').to_owned(),
                template: None,
                range: m.range.clone(),
            })
        })
        .collect();
    let templates: Vec<(String, Range<usize>)> = bodies
        .iter()
        .filter(|b| b.function == "template")
        .map(|b| (b.name.clone(), b.range.clone()))
        .collect();
    for body in &mut bodies {
        body.template = templates
            .iter()
            .filter(|(_, r)| r.start < body.range.start && body.range.end <= r.end)
            .min_by_key(|(_, r)| r.end - r.start)
            .map(|(n, _)| n.clone());
    }
    Ok(bodies)
}

/// The vocabulary call a literal GN rewrite is, if upstream agrees: a
/// condition rewritten, extended or set, or a target declared with another
/// call.
fn gn_rewrite(
    file: &mut File,
    upstream: &Upstream,
    bodies: &[GnBody],
    pattern: &Pattern,
    comment: &str,
) -> Result<Option<Item>> {
    static CONDITION: std::sync::LazyLock<regex::Regex> =
        std::sync::LazyLock::new(|| regex::Regex::new(r"^if \((.+)\) \{$").expect("valid"));
    static TARGET: std::sync::LazyLock<regex::Regex> = std::sync::LazyLock::new(|| {
        regex::Regex::new(r#"^(\w+)\("([^"]+)"\) \{$"#).expect("valid")
    });
    let Some((text, replace)) = &pattern.rewrite else {
        return Ok(None);
    };
    let count = pattern.ranges(upstream.source).unwrap_or_default().len();
    if count == 0 {
        return Ok(None);
    }
    if let (Some(old), Some(new)) = (CONDITION.captures(text), CONDITION.captures(replace)) {
        let (old, new) = (&old[1], &new[1]);
        // Every `if` on the condition, as `gn.condition` binds them.
        let rules = [Rule::new(
            "conditions",
            serde_json::json!({"kind": "if_statement", "has": {"field": "condition", "regex": crate::code::spaced(old)}}),
        )];
        let found = upstream.ast_grep.scan(Language::Gn, &rules, upstream.source)?;
        if found["conditions"].len() != count {
            return Ok(None);
        }
        let loose = |t: &str| t.contains("||") || t.contains('?');
        let action = match (
            new.strip_prefix(&format!("{old} && ")),
            new.strip_prefix(&format!("{old} || ")),
        ) {
            (Some(clause), _) if !loose(old) && (!loose(clause) || clause.starts_with('(')) => {
                format!("add_and = {}", quote(clause))
            }
            (_, Some(clause)) if !clause.contains('?') => format!("add_or = {}", quote(clause)),
            _ => format!("set_condition = {}", quote(new)),
        };
        let expect = if count > 1 && action.starts_with("set_condition") {
            format!(", expect = {count}")
        } else if count > 1 {
            return Ok(None);
        } else {
            String::new()
        };
        return Ok(Some(Item::Call {
            comment: comment.to_owned(),
            call: format!("gn.condition({}, {action}{expect})", quote(old)),
            pattern: None,
        }));
    }
    if let (Some(old), Some(new)) = (TARGET.captures(text), TARGET.captures(replace)) {
        let (function, name) = (old[1].to_owned(), old[2].to_owned());
        let declared = bodies.iter().filter(|b| b.name == name && b.function == function).count();
        if new[2] != *name || new[1] == *function || count != 1 || declared != 1 {
            return Ok(None);
        }
        let index = gn_target(file, None, name, Some(function));
        file.gn_targets[index].retype = Some(new[1].to_owned());
        file.gn_targets[index].comments.push(comment.to_owned());
        return Ok(Some(Item::GnTemplate(None)));
    }
    Ok(None)
}

/// Turns literal GN rewrites into vocabulary, and moves each other regex
/// matching only within one target's or template's body into its scope,
/// where `gn.target` or `gn.template` binds it once.
fn scope_gn_regexes(file: &mut File, upstream: &Upstream) -> Result<()> {
    let bodies = gn_bodies(upstream)?;
    let items = std::mem::take(&mut file.items);
    for item in items {
        let Item::Call { comment, call, pattern: Some(pattern) } = &item else {
            file.items.push(item);
            continue;
        };
        match gn_rewrite(file, upstream, &bodies, pattern, comment)? {
            Some(Item::GnTemplate(None)) => {
                if !file.items.iter().any(|i| matches!(i, Item::GnTemplate(None))) {
                    file.items.push(Item::GnTemplate(None));
                }
                continue;
            }
            Some(rewritten) => {
                file.items.push(rewritten);
                continue;
            }
            None => {}
        }
        let ranges = pattern.ranges(upstream.source).unwrap_or_default();
        let held = bodies
            .iter()
            .filter(|b| {
                !ranges.is_empty()
                    && ranges.iter().all(|r| b.range.start <= r.start && r.end <= b.range.end)
            })
            .min_by_key(|b| b.range.end - b.range.start);
        let matches_alone = held.is_some_and(|b| {
            let start = b.range.start;
            let within: Vec<Range<usize>> = pattern
                .ranges(&upstream.source[b.range.clone()])
                .unwrap_or_default()
                .into_iter()
                .map(|r| start + r.start..start + r.end)
                .collect();
            within == ranges
        });
        let Some(held) = held.filter(|_| matches_alone) else {
            file.items.push(item);
            continue;
        };
        let regex = (comment.clone(), call.clone());
        if held.function == "template" {
            if bodies.iter().filter(|b| b.function == "template" && b.name == held.name).count()
                != 1
            {
                file.items.push(item);
                continue;
            }
            let template = Some(held.name.clone());
            if !file.items.iter().any(|i| matches!(i, Item::GnTemplate(t) if *t == template)) {
                file.items.push(Item::GnTemplate(template));
            }
            file.gn_template_regexes.push((held.name.clone(), regex));
            continue;
        }
        // A target outside templates binds by name anywhere in the file;
        // one in a template, within it. Its call tells twins apart.
        let twins = |function: Option<&str>| {
            bodies
                .iter()
                .filter(|b| b.function != "template" && b.name == held.name)
                .filter(|b| held.template.is_none() || b.template == held.template)
                .filter(|b| function.is_none_or(|f| b.function == f))
                .count()
        };
        let kind = match (twins(None), twins(Some(&held.function))) {
            (1, _) => None,
            (_, 1) => Some(held.function.clone()),
            _ => {
                file.items.push(item);
                continue;
            }
        };
        // A target the file declares outside templates binds it already.
        let unscoped = file.gn_targets.iter().position(|t| {
            t.template.is_none() && t.name == held.name && (t.kind.is_none() || t.kind == kind)
        });
        let index = match unscoped {
            Some(index) => index,
            None => gn_target(file, held.template.clone(), held.name.clone(), kind),
        };
        file.gn_targets[index].regexes.push(regex);
    }
    // Each template's targets render once, where the first item puts them.
    let mut seen = Vec::new();
    file.items.retain(|item| match item {
        Item::GnTemplate(template) if seen.contains(template) => false,
        Item::GnTemplate(template) => {
            seen.push(template.clone());
            true
        }
        _ => true,
    });
    Ok(())
}

/// Moves each regex matching only within one of `definitions`, the
/// innermost, into its scope, nested in the types holding it.
fn scope_nested_regexes(file: &mut File, upstream: &Upstream, definitions: &[NestedDefinition]) {
    let items = std::mem::take(&mut file.items);
    for item in items {
        let Item::Call { comment, call, pattern: Some(pattern) } = &item else {
            file.items.push(item);
            continue;
        };
        let ranges = pattern.ranges(upstream.source).unwrap_or_default();
        let held = definitions
            .iter()
            .filter(|d| {
                !ranges.is_empty()
                    && ranges.iter().all(|r| d.range.start <= r.start && r.end <= d.range.end)
            })
            .min_by_key(|d| d.range.end - d.range.start);
        let matches_alone = held.is_some_and(|d| {
            let start = d.range.start;
            let within: Vec<Range<usize>> = pattern
                .ranges(&upstream.source[d.range.clone()])
                .unwrap_or_default()
                .into_iter()
                .map(|r| start + r.start..start + r.end)
                .collect();
            within == ranges
        });
        let Some(held) = held.filter(|_| matches_alone) else {
            file.items.push(item);
            continue;
        };
        let (top, rest) = held.path.split_first().expect("a path has a scope");
        let index = match file.nested_scopes.iter().position(|s| s.kind == top.0 && s.name == top.1)
        {
            Some(index) => index,
            None => {
                file.nested_scopes.push(NestedScope {
                    kind: top.0,
                    name: top.1.clone(),
                    children: Vec::new(),
                    regexes: Vec::new(),
                });
                file.items.push(Item::NestedScope(file.nested_scopes.len() - 1));
                file.nested_scopes.len() - 1
            }
        };
        file.nested_scopes[index].at(rest).regexes.push((comment.clone(), call.clone()));
    }
}

/// Moves each regex matching only within one function, or else one type,
/// into its scope, where `cxx.function` or `cxx.type` binds it once.
fn scope_regexes(file: &mut File, upstream: &Upstream) -> Result<()> {
    match Language::of(upstream.file) {
        Some(Language::Java) => {
            scope_nested_regexes(file, upstream, &java_definitions(upstream)?);
            return Ok(());
        }
        Some(Language::TypeScript) => {
            scope_nested_regexes(file, upstream, &ts_definitions(upstream)?);
            return Ok(());
        }
        Some(Language::Python) => {
            scope_nested_regexes(file, upstream, &py_definitions(upstream)?);
            return Ok(());
        }
        Some(Language::Gn) => return scope_gn_regexes(file, upstream),
        Some(Language::Cxx) => {}
        _ => return Ok(()),
    }
    let (functions, types) = definitions(upstream)?;
    let items = std::mem::take(&mut file.items);
    for item in items {
        let Item::Call { comment, call, pattern: Some(pattern) } = &item else {
            file.items.push(item);
            continue;
        };
        let ranges = pattern.ranges(upstream.source).unwrap_or_default();
        if ranges.is_empty() {
            file.items.push(item);
            continue;
        }
        if let Some(name) = holding(upstream.source, &functions, pattern, &ranges) {
            let index = file.function(&name);
            file.functions[index].regexes.push((comment.clone(), call.clone()));
        } else if let Some(name) = holding(upstream.source, &types, pattern, &ranges) {
            file.type_mut(&name).regexes.push((comment.clone(), call.clone()));
        } else {
            file.items.push(item);
        }
    }
    Ok(())
}

/// `star` as `lucicfg fmt`, the formatter `git cl format` runs on `.star`
/// files, formats it.
fn format_star(star: &str) -> Result<String> {
    use std::io::Write;
    let lucicfg = if cfg!(windows) { "lucicfg.bat" } else { "lucicfg" };
    let mut child = std::process::Command::new(lucicfg)
        .args(["fmt", "-stdio", "plaster.star"])
        .stdin(std::process::Stdio::piped())
        .stdout(std::process::Stdio::piped())
        .stderr(std::process::Stdio::piped())
        .spawn()
        .map_err(|e| anyhow!("running {lucicfg}, which depot_tools provides: {e}"))?;
    child.stdin.take().expect("stdin is piped").write_all(star.as_bytes())?;
    let output = child.wait_with_output()?;
    if !output.status.success() {
        bail!("{lucicfg} fmt failed: {}", String::from_utf8_lossy(&output.stderr));
    }
    Ok(String::from_utf8(output.stdout)?)
}

/// Converts the YAML plaster `yaml`.
pub fn convert(yaml: &str) -> Converted {
    convert_in(yaml, None)
}

/// Converts the YAML plaster `yaml`, with each regex scoped to the
/// definition in `upstream` it matches only within.
pub fn convert_in(yaml: &str, upstream: Option<&Upstream>) -> Converted {
    let mut rewriters = BTreeSet::new();
    let star = (|| -> Result<String> {
        let document: Value = serde_yaml::from_str(yaml)?;
        // Scopes are always matched with macros blanked, so the flags need no
        // conversion.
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
            if let Some((key, _)) =
                item.iter().find(|(k, _)| !matches!(k.as_str(), Some("description" | "count")))
            {
                rewriters.insert(key.as_str().unwrap_or_default().to_owned());
            }
            if let Err(error) = convert_substitution(&mut file, item)
                && failure.is_none()
            {
                failure = Some(error);
            }
        }
        if let Some(error) = failure {
            return Err(error);
        }
        if let Some(upstream) = upstream {
            scope_regexes(&mut file, upstream)?;
        }
        Ok(align_snippets(&format_star(&render(&file)?)?))
    })();
    Converted { rewriters, star }
}

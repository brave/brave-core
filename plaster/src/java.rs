// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Java vocabulary: bindings and edits, recorded on the graph.

use std::collections::BTreeMap;
use std::ops::Range;
use std::sync::LazyLock;

use anyhow::Result;
use regex::Regex;
use serde_json::{json, Value};

use crate::ast_grep::{AstGrep, Match, Matches, Rule};
use crate::decl::{Action, Kind};
use crate::edit::{indent_lines, line_indent};
use crate::graph::{Edit, Graph, NodeId, Resolution};

const LANGUAGE: &str = "java";
const IMPORTS: &str = "imports";
const PACKAGE: &str = "package";

/// Modifiers in the order Java style writes them.
const ORDER: &[&str] = &[
    "public",
    "protected",
    "private",
    "abstract",
    "static",
    "final",
    "transient",
    "volatile",
    "synchronized",
    "native",
    "strictfp",
    "default",
    "sealed",
    "non-sealed",
];

const VISIBILITY: &[&str] = &["public", "protected", "private"];

/// google-java-format's AOSP import groups, after the static imports;
/// imports matching none come last.
const IMPORT_GROUPS: &[&str] = &[
    "android",
    "androidx",
    "com.android",
    "dalvik",
    "libcore",
    "com",
    "junit",
    "net",
    "org",
    "java",
    "javax",
];

/// An annotation, which a modifier list may hold, or a keyword.
static MODIFIER_TOKEN: LazyLock<Regex> = LazyLock::new(|| {
    Regex::new(r"@[\w.]+(?:\s*\((?:[^()]|\([^()]*\))*\))?|\b[a-z]+(?:-[a-z]+)?\b").expect("valid")
});

/// The name an entry declares: `BRAVE` of `BRAVE = 100` or `BRAVE(3)`.
fn entry_name(entry: &str) -> &str {
    let end = entry.find(|c: char| !c.is_alphanumeric() && c != '_').unwrap_or(entry.len());
    &entry[..end]
}

fn exact(text: &str) -> String {
    format!("^{}$", regex::escape(text))
}

fn optional_capture(with: Value, without: Value) -> Value {
    json!({"any": [{"has": with}, {"not": {"has": without}}]})
}

/// Any of the bodies a type's members sit in.
fn body_of(owner: Value) -> Value {
    json!({"any": [
        {"kind": "class_body", "inside": owner},
        {"kind": "interface_body", "inside": owner},
        {"kind": "annotation_type_body", "inside": owner},
        {"kind": "enum_body_declarations", "inside": {"kind": "enum_body", "inside": owner}},
    ]})
}

/// The declaration a node is: a member directly in its enclosing type's
/// body, or a construct anywhere within its enclosing scope.
fn declaration(graph: &Graph, id: NodeId) -> Value {
    let node = &graph.nodes[id];
    let within_code = matches!(node.kind, Kind::JavaAnonymous | Kind::JavaConstruction);
    let inside = match node.parent {
        Some(parent) if within_code => {
            let mut owner = declaration(graph, parent);
            owner["stopBy"] = json!("end");
            Some(owner)
        }
        Some(parent) => Some(body_of(declaration(graph, parent))),
        None if within_code => None,
        None => Some(json!({"kind": "program"})),
    };
    let name = json!({"field": "name", "regex": exact(&node.name)});
    let mut rule = match node.kind {
        Kind::JavaType => json!({
            "any": [
                {"kind": "class_declaration"},
                {"kind": "interface_declaration"},
                {"kind": "enum_declaration"},
                {"kind": "record_declaration"},
                {"kind": "annotation_type_declaration"},
            ],
            "has": name,
        }),
        Kind::JavaEnum => json!({"kind": "enum_declaration", "has": name}),
        Kind::JavaIntDef => json!({"kind": "annotation_type_declaration", "has": name}),
        Kind::JavaMethod => json!({"kind": "method_declaration", "has": name}),
        Kind::JavaConstructor => json!({"kind": "constructor_declaration"}),
        Kind::JavaField => {
            json!({"kind": "field_declaration", "has": {"field": "declarator", "has": name}})
        }
        Kind::JavaAnonymous => json!({
            "kind": "object_creation_expression",
            "has": {"field": "type", "regex": format!("^{}(<.*>)?$", regex::escape(&node.name))},
        }),
        // The type constructed, or the type a constructor reference names.
        Kind::JavaConstruction => json!({
            "regex": exact(&node.name),
            "all": [{"any": [
                {"kind": "type_identifier"},
                {"kind": "scoped_type_identifier"},
                {"kind": "identifier"},
                {"kind": "scoped_identifier"},
                {"kind": "field_access"},
            ]}],
            "any": [
                {"inside": {"kind": "object_creation_expression", "field": "type"}},
                {"inside": {"kind": "generic_type", "inside": {"kind": "object_creation_expression", "field": "type"}}},
                {"nthChild": 1, "inside": {"kind": "method_reference", "regex": "::\\s*new$"}},
            ],
        }),
        _ => unreachable!("only Java declarations have a declaration rule"),
    };
    if let Some(inside) = inside {
        rule["inside"] = inside;
    }
    rule
}

/// The node's rule, capturing what its actions edit.
fn scope_rule(graph: &Graph, id: NodeId) -> Rule {
    let node = &graph.nodes[id];
    let mut rule = declaration(graph, id);
    let modifiers = optional_capture(
        json!({"kind": "modifiers", "pattern": "$MODIFIERS"}),
        json!({"kind": "modifiers"}),
    );
    let optional = |field: &str, capture: &str| {
        optional_capture(
            json!({"field": field, "pattern": format!("${capture}")}),
            json!({"field": field, "pattern": "$_"}),
        )
    };
    let captures = match node.kind {
        Kind::JavaType | Kind::JavaEnum | Kind::JavaIntDef => json!([
            {"has": {"field": "name", "pattern": "$NAME"}},
            {"has": {"field": "body", "pattern": "$BODY"}},
            modifiers,
            optional("superclass", "SUPER"),
            optional("interfaces", "INTERFACES"),
            optional("type_parameters", "TYPE_PARAMETERS"),
        ]),
        Kind::JavaMethod | Kind::JavaConstructor => json!([modifiers, optional("body", "BODY")]),
        Kind::JavaField => json!([
            modifiers,
            {"has": {
                "field": "declarator",
                "pattern": "$DECLARATOR",
                "has": {"field": "name", "regex": exact(&node.name)},
                "all": [optional("value", "VALUE")],
            }},
        ]),
        Kind::JavaAnonymous => json!([
            {"has": {"kind": "class_body", "pattern": "$BODY"}},
            {"has": {"field": "arguments", "pattern": "$ARGS"}},
        ]),
        Kind::JavaConstruction => json!(null),
        _ => unreachable!("only Java declarations have a scope rule"),
    };
    if !captures.is_null() {
        rule["all"] = captures;
    }
    Rule::new(&format!("node_{id}"), rule)
}

/// The constants of an enum, or of an `@IntDef` annotation type.
fn constants_rule(graph: &Graph, id: NodeId) -> Rule {
    let owner = declaration(graph, id);
    let rule = match graph.nodes[id].kind {
        Kind::JavaEnum => json!({
            "kind": "enum_constant",
            "inside": {"kind": "enum_body", "inside": owner},
        }),
        _ => json!({
            "kind": "constant_declaration",
            "inside": {"kind": "annotation_type_body", "inside": owner},
            "all": [{"has": {
                "field": "declarator",
                "all": [
                    {"has": {"field": "name", "pattern": "$NAME"}},
                    {"has": {"field": "value", "pattern": "$VALUE"}},
                ],
            }}],
        }),
    };
    Rule::new(&format!("node_{id}_constants"), rule)
}

/// The values an `@IntDef` lists, and comments among them.
fn intdef_values_rule(graph: &Graph, id: NodeId) -> Rule {
    Rule::new(
        &format!("node_{id}_values"),
        json!({
            "any": [
                {"kind": "field_access"},
                {"kind": "identifier"},
                {"kind": "scoped_identifier"},
                {"kind": "line_comment"},
                {"kind": "block_comment"},
            ],
            "inside": {
                "kind": "element_value_array_initializer",
                "inside": {
                    "kind": "annotation_argument_list",
                    "inside": {
                        "kind": "annotation",
                        "has": {"field": "name", "regex": "^IntDef$"},
                        "inside": {"kind": "modifiers", "inside": declaration(graph, id)},
                    },
                },
            },
        }),
    )
}

/// The parameters of each declaration the node may be.
fn params_rule(graph: &Graph, id: NodeId) -> Rule {
    Rule::new(
        &format!("node_{id}_params"),
        json!({
            "any": [{"kind": "formal_parameter"}, {"kind": "spread_parameter"}],
            "inside": {"kind": "formal_parameters", "inside": declaration(graph, id)},
            "all": [optional_capture(
                json!({"field": "type", "pattern": "$TYPE"}),
                json!({"field": "type", "pattern": "$_"}),
            )],
        }),
    )
}

/// A constructor's opening `super(...)` or `this(...)`.
fn invocation_rule(graph: &Graph, id: NodeId) -> Rule {
    Rule::new(
        &format!("node_{id}_invocation"),
        json!({
            "kind": "explicit_constructor_invocation",
            "inside": {"kind": "constructor_body", "inside": declaration(graph, id)},
        }),
    )
}

fn collapse(text: &str) -> String {
    text.split_whitespace().collect::<Vec<_>>().join(" ")
}

/// An import as written: whether it is static, and the name it imports.
#[derive(Clone, Debug, PartialEq, Eq, PartialOrd, Ord)]
struct Import {
    group: usize,
    name: String,
    is_static: bool,
}

impl Import {
    fn parse(spelling: &str) -> Import {
        let spelling = collapse(spelling.trim().trim_start_matches("import").trim_end_matches(';'));
        let (is_static, name) = match spelling.strip_prefix("static ") {
            Some(name) => (true, name.trim().to_owned()),
            None => (false, spelling),
        };
        // The longest matching prefix decides, so `com.android` is not `com`.
        let group = if is_static {
            0
        } else {
            IMPORT_GROUPS
                .iter()
                .enumerate()
                .filter(|(_, prefix)| name == **prefix || name.starts_with(&format!("{prefix}.")))
                .max_by_key(|(_, prefix)| prefix.len())
                .map_or(IMPORT_GROUPS.len() + 1, |(rank, _)| rank + 1)
        };
        Import { group, name, is_static }
    }

    fn statement(&self) -> String {
        match self.is_static {
            true => format!("import static {};", self.name),
            false => format!("import {};", self.name),
        }
    }
}

struct Resolver<'a> {
    graph: &'a Graph,
    source: &'a str,
    found: &'a Matches,
    resolution: Resolution,
}

impl Resolver<'_> {
    fn matches(&self, rule: &str) -> &[Match] {
        self.found.get(rule).map(Vec::as_slice).unwrap_or(&[])
    }

    /// The node's single binding, with its captures.
    fn single(&self, id: NodeId) -> Option<&Match> {
        let [range] = self.resolution.bindings.get(&id)?.as_slice() else {
            return None;
        };
        self.matches(&format!("node_{id}")).iter().find(|m| m.range == *range)
    }

    fn bind(&mut self, id: NodeId) {
        let node = &self.graph.nodes[id];
        let whole = 0..self.source.len();
        let parent = match node.parent {
            Some(p) => self.single(p).map(|m| m.range.clone()),
            None => Some(whole),
        };
        let Some(parent) = parent else {
            self.resolution.bindings.insert(id, Vec::new());
            return;
        };
        let params = self.matches(&format!("node_{id}_params"));
        let found = self
            .matches(&format!("node_{id}"))
            .iter()
            .filter(|m| parent.start <= m.range.start && m.range.end <= parent.end)
            .filter(|m| match &node.qualifier {
                None => true,
                Some(wanted) if node.kind == Kind::JavaAnonymous => {
                    let args = &self.source[m.captures["ARGS"].clone()];
                    collapse(args.trim_start_matches('(').trim_end_matches(')')) == *wanted
                }
                Some(wanted) => {
                    let types: Vec<String> = params
                        .iter()
                        .filter(|p| m.range.start <= p.range.start && p.range.end <= m.range.end)
                        .map(|p| self.param_type(p))
                        .collect();
                    types.join(", ") == *wanted
                }
            })
            .map(|m| m.range.clone())
            .collect();
        self.resolution.bindings.insert(id, found);
    }

    /// A parameter's type as written, `String...` for varargs.
    fn param_type(&self, param: &Match) -> String {
        match param.captures.get("TYPE") {
            Some(range) => collapse(&self.source[range.clone()]),
            None => {
                let text = &self.source[param.range.clone()];
                collapse(text.rsplit_once(char::is_whitespace).map_or(text, |(ty, _)| ty))
            }
        }
    }

    fn edit(&mut self, id: NodeId, index: usize, range: Range<usize>, text: String) {
        self.resolution.edits.push(Edit {
            range,
            text,
            within: Some(id),
            creates: None,
            made_by: vec![(id, index)],
            origin: self.graph.nodes[id].origin.clone(),
        });
    }

    fn conflict(&mut self, id: NodeId, message: String) {
        self.resolution.conflicts.push((id, message));
    }

    /// The keywords among the declaration's modifiers, with their spans.
    fn keywords(&self, found: &Match) -> Vec<(String, Range<usize>)> {
        let Some(modifiers) = found.captures.get("MODIFIERS") else {
            return Vec::new();
        };
        MODIFIER_TOKEN
            .find_iter(&self.source[modifiers.clone()])
            .filter(|t| !t.as_str().starts_with('@'))
            .map(|t| {
                (t.as_str().to_owned(), modifiers.start + t.start()..modifiers.start + t.end())
            })
            .collect()
    }

    /// Where the declaration's first token past its modifiers starts.
    fn after_modifiers(&self, found: &Match) -> usize {
        match found.captures.get("MODIFIERS") {
            Some(modifiers) => {
                let rest = &self.source[modifiers.end..];
                modifiers.end + rest.len() - rest.trim_start().len()
            }
            None => found.range.start,
        }
    }

    /// The span of a keyword and the blanks after it.
    fn with_blanks(&self, range: &Range<usize>) -> Range<usize> {
        let rest = &self.source[range.end..];
        range.start..range.end + rest.len() - rest.trim_start_matches([' ', '\t']).len()
    }

    fn set_visibility(&mut self, id: NodeId, index: usize, visibility: &str) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let keywords = self.keywords(&found);
        let current = keywords.iter().find(|(k, _)| VISIBILITY.contains(&k.as_str()));
        match (current, visibility) {
            (Some((k, _)), v) if k == v => self.conflict(id, format!("is already {v}")),
            (None, "package") => self.conflict(id, "is already package-private".to_owned()),
            (Some((_, range)), "package") => {
                let range = self.with_blanks(range);
                self.edit(id, index, range, String::new());
            }
            (Some((_, range)), v) => self.edit(id, index, range.clone(), v.to_owned()),
            (None, v) => {
                let at =
                    keywords.first().map_or_else(|| self.after_modifiers(&found), |(_, r)| r.start);
                self.edit(id, index, at..at, format!("{v} "));
            }
        }
    }

    fn add_modifiers(&mut self, id: NodeId, index: usize, modifiers: &[String]) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let keywords = self.keywords(&found);
        let rank = |m: &str| ORDER.iter().position(|o| *o == m).unwrap_or(ORDER.len());
        let mut sorted: Vec<&String> = modifiers.iter().collect();
        sorted.sort_by_key(|m| rank(m));
        for modifier in sorted {
            if keywords.iter().any(|(k, _)| k == modifier) {
                self.conflict(id, format!("is already {modifier}"));
                continue;
            }
            let (at, text) = match keywords.iter().find(|(k, _)| rank(k) > rank(modifier)) {
                Some((_, range)) => (range.start, format!("{modifier} ")),
                None => match keywords.last() {
                    Some((_, range)) => (range.end, format!(" {modifier}")),
                    None => (self.after_modifiers(&found), format!("{modifier} ")),
                },
            };
            self.edit(id, index, at..at, text);
        }
    }

    fn drop_modifiers(&mut self, id: NodeId, index: usize, modifiers: &[String]) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let keywords = self.keywords(&found);
        for modifier in modifiers {
            match keywords.iter().find(|(k, _)| k == modifier) {
                Some((_, range)) => {
                    let range = self.with_blanks(range);
                    self.edit(id, index, range, String::new());
                }
                None => self.conflict(id, format!("is not {modifier}")),
            }
        }
    }

    /// Where a type's head ends: after its name and type parameters.
    fn head_end(found: &Match) -> usize {
        let name = &found.captures["NAME"];
        found.captures.get("TYPE_PARAMETERS").map_or(name.end, |t| t.end)
    }

    fn set_extends(&mut self, id: NodeId, index: usize, base: &str) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        match found.captures.get("SUPER") {
            Some(superclass) => {
                let text = &self.source[superclass.clone()];
                let named = text.trim_start_matches("extends");
                let start = superclass.start + text.len() - named.trim_start().len();
                self.edit(id, index, start..superclass.end, base.to_owned());
            }
            None => {
                let at = Self::head_end(&found);
                self.edit(id, index, at..at, format!(" extends {base}"));
            }
        }
    }

    fn add_implements(&mut self, id: NodeId, index: usize, interfaces: &[String]) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let list = interfaces.join(", ");
        match found.captures.get("INTERFACES") {
            Some(existing) => self.edit(id, index, existing.end..existing.end, format!(", {list}")),
            None => {
                let at =
                    found.captures.get("SUPER").map_or_else(|| Self::head_end(&found), |s| s.end);
                self.edit(id, index, at..at, format!(" implements {list}"));
            }
        }
    }

    /// The indent of the first line in `body` that is code, if any.
    fn inner_indent(&self, body: &Range<usize>) -> Option<String> {
        let inner = &self.source[body.start + 1..body.end - 1];
        inner
            .lines()
            .skip(1)
            .find(|l| {
                let line = l.trim_start();
                !line.is_empty()
                    && !line.starts_with("//")
                    && !line.starts_with("/*")
                    && !line.starts_with('*')
            })
            .map(|l| l[..l.len() - l.trim_start().len()].to_owned())
    }

    /// Code into the body of `found`: `at_start`, after the `{` (and a
    /// constructor's `super(...)`), or at its end. A blank line the code
    /// opens or ends with sets it apart.
    fn insert_in_body(&mut self, id: NodeId, index: usize, code: &str, at_start: bool) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let Some(body) = found.captures.get("BODY").cloned() else {
            self.conflict(id, "has no body".to_owned());
            return;
        };
        let outer = line_indent(self.source, found.range.start).to_owned();
        let indent = self.inner_indent(&body).unwrap_or_else(|| format!("{outer}    "));
        let code = indent_lines(code, &indent);
        if self.source[body.start + 1..body.end - 1].trim().is_empty() {
            self.edit(id, index, body.clone(), format!("{{\n{code}\n{outer}}}"));
            return;
        }
        if at_start {
            let invocation = self
                .matches(&format!("node_{id}_invocation"))
                .iter()
                .find(|m| body.start <= m.range.start && m.range.end <= body.end)
                .map(|m| m.range.end);
            let at = invocation.unwrap_or(body.start + 1);
            self.edit(id, index, at..at, format!("\n{code}"));
        } else {
            let close = body.end - 1;
            let line_start = self.source[..close].rfind('\n').map_or(0, |i| i + 1);
            if self.source[line_start..close].trim().is_empty() {
                let at = line_start - 1;
                self.edit(id, index, at..at, format!("\n{code}"));
            } else {
                self.edit(id, index, close..close, format!("\n{code}\n{outer}"));
            }
        }
    }

    fn set_value(&mut self, id: NodeId, index: usize, value: &str) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        match found.captures.get("VALUE") {
            Some(existing) => self.edit(id, index, existing.clone(), value.to_owned()),
            None => {
                let end = found.captures["DECLARATOR"].end;
                self.edit(id, index, end..end, format!(" = {value}"));
            }
        }
    }

    fn existing_imports(&self) -> Vec<(Import, Range<usize>)> {
        self.matches(IMPORTS)
            .iter()
            .map(|m| (Import::parse(&self.source[m.range.clone()]), m.range.clone()))
            .collect()
    }

    fn line_start(&self, offset: usize) -> usize {
        self.source[..offset].rfind('\n').map_or(0, |i| i + 1)
    }

    /// Each import where google-java-format orders it: among its group, or
    /// as a group of its own, set apart by blank lines.
    fn add_imports(&mut self, id: NodeId, index: usize, names: &[String]) {
        let removed: Vec<Import> = self.graph.nodes[id]
            .actions
            .iter()
            .filter_map(|a| match a {
                Action::RemoveImports(names) => Some(names.iter().map(|n| Import::parse(n))),
                _ => None,
            })
            .flatten()
            .collect();
        let all = self.existing_imports();
        if let Some((import, _)) =
            all.iter().find(|(e, _)| names.iter().any(|n| Import::parse(n) == *e))
        {
            self.conflict(id, format!("`{}` is already imported", import.statement()));
            return;
        }
        // Placed among the imports that remain.
        let existing: Vec<(Import, Range<usize>)> =
            all.into_iter().filter(|(e, _)| !removed.contains(e)).collect();
        let mut added: Vec<Import> = Vec::new();
        for name in names {
            let import = Import::parse(name);
            if added.contains(&import) {
                self.conflict(id, format!("`{}` is already imported", import.statement()));
                continue;
            }
            added.push(import);
        }
        added.sort();
        // Insertions at one offset, in order; a new group's lines are kept
        // together as a block.
        let mut insertions: BTreeMap<usize, Vec<(usize, String, bool)>> = BTreeMap::new();
        for import in added {
            let same_group: Vec<&(Import, Range<usize>)> =
                existing.iter().filter(|(e, _)| e.group == import.group).collect();
            let at = if let Some((_, range)) = same_group.iter().find(|(e, _)| *e > import) {
                self.line_start(range.start)
            } else if let Some((_, range)) = same_group.last() {
                range.end
            } else if let Some((_, range)) = existing.iter().find(|(e, _)| e.group > import.group) {
                self.line_start(range.start)
            } else if let Some((_, range)) = existing.last() {
                range.end
            } else if let Some(package) = self.matches(PACKAGE).first() {
                package.range.end
            } else {
                self.conflict(id, "the file has no package or imports to add after".to_owned());
                return;
            };
            let new_group = same_group.is_empty();
            insertions.entry(at).or_default().push((import.group, import.statement(), new_group));
        }
        for (at, lines) in insertions {
            let before = self.source[at..].starts_with("import");
            let mut text = String::new();
            let mut previous: Option<usize> = None;
            for (group, statement, new_group) in &lines {
                let starts_group = previous != Some(*group);
                if before {
                    if starts_group && previous.is_some() {
                        text.push('\n');
                    }
                    text.push_str(statement);
                    text.push('\n');
                } else {
                    text.push_str(if *new_group && starts_group { "\n\n" } else { "\n" });
                    text.push_str(statement);
                }
                previous = Some(*group);
            }
            // A new group ahead of an existing one is set apart from it.
            if before && lines.last().is_some_and(|(_, _, new_group)| *new_group) {
                text.push('\n');
            }
            self.edit(id, index, at..at, text);
        }
    }

    fn remove_imports(&mut self, id: NodeId, index: usize, names: &[String]) {
        let existing = self.existing_imports();
        for name in names {
            let import = Import::parse(name);
            let Some(position) = existing.iter().position(|(e, _)| *e == import) else {
                self.conflict(id, format!("`{}` is not imported", import.statement()));
                continue;
            };
            let range = &existing[position].1;
            let start = self.line_start(range.start);
            let mut end = (range.end + 1).min(self.source.len());
            // The last of its group takes a blank line around it along.
            let alone = existing.iter().filter(|(e, _)| e.group == import.group).count() == 1;
            if alone && self.source[end..].starts_with('\n') {
                end += 1;
            }
            self.edit(id, index, start..end, String::new());
        }
    }

    /// The node's matches of an auxiliary rule within its binding, in order.
    fn within(&self, id: NodeId, rule: &str) -> Vec<Match> {
        let Some(found) = self.single(id) else {
            return Vec::new();
        };
        let range = found.range.clone();
        let mut inner: Vec<Match> = self
            .matches(&format!("node_{id}_{rule}"))
            .iter()
            .filter(|m| range.start <= m.range.start && m.range.end <= range.end)
            .cloned()
            .collect();
        inner.sort_by_key(|m| m.range.start);
        inner
    }

    /// Whether code precedes `offset` on its line.
    fn follows_code(&self, offset: usize) -> bool {
        !self.source[self.line_start(offset)..offset].trim().is_empty()
    }

    /// Entries after `last`, the last of a comma-separated list: on its line
    /// if the list is written on one, else each on a line of its own, in the
    /// list's trailing comma style.
    fn append_to_list(
        &mut self,
        id: NodeId,
        index: usize,
        last: &Range<usize>,
        entries: &[String],
    ) {
        let rest = &self.source[last.end..];
        let spaces = rest.len() - rest.trim_start_matches([' ', '\t']).len();
        let trailing = rest[spaces..].starts_with(',');
        if self.follows_code(last.start) && !trailing {
            let text: String = entries.iter().map(|e| format!(", {e}")).collect();
            self.edit(id, index, last.end..last.end, text);
            return;
        }
        let indent = line_indent(self.source, last.start).to_owned();
        if trailing {
            let text: String = entries.iter().map(|e| format!("\n{indent}{e},")).collect();
            let at = last.end + spaces + 1;
            self.edit(id, index, at..at, text);
        } else {
            let lines: Vec<String> = entries.iter().map(|e| format!("\n{indent}{e}")).collect();
            self.edit(id, index, last.end..last.end, format!(",{}", lines.join(",")));
        }
    }

    fn add_enum_constants(&mut self, id: NodeId, index: usize, entries: &[String]) {
        let constants = self.within(id, "constants");
        let Some(last) = constants.last().map(|m| m.range.clone()) else {
            if self.single(id).is_some() {
                self.conflict(id, "has no constants".to_owned());
            }
            return;
        };
        self.append_to_list(id, index, &last, entries);
    }

    /// The constants, each taking `NUM_ENTRIES`'s value onwards if there is
    /// one, which then follows them; and their `@IntDef` values.
    fn add_intdef_entries(&mut self, id: NodeId, index: usize, entries: &[String]) {
        if self.single(id).is_none() {
            return;
        }
        let constants = self.within(id, "constants");
        let text = |m: &Match, capture: &str| self.source[m.captures[capture].clone()].to_owned();
        let values: Vec<Match> = self
            .within(id, "values")
            .into_iter()
            .filter(|m| {
                let value = &self.source[m.range.clone()];
                !value.starts_with("//") && !value.starts_with("/*")
            })
            .collect();
        let (Some(last_constant), Some(last_value)) = (constants.last(), values.last()) else {
            self.conflict(id, "has no constants or no `@IntDef` list".to_owned());
            return;
        };
        let count = constants.iter().find(|c| text(c, "NAME") == "NUM_ENTRIES");
        let mut previous = match count {
            Some(count) => Some(text(count, "VALUE")),
            None => Some(format!("{} + 1", text(last_constant, "NAME"))),
        };
        let mut lines = Vec::new();
        let mut last_name = String::new();
        for entry in entries {
            let (name, value) = match entry.split_once('=') {
                Some((name, value)) => (name.trim().to_owned(), value.trim().to_owned()),
                None => (entry.trim().to_owned(), previous.take().expect("set each turn")),
            };
            lines.push(format!("int {name} = {value};"));
            previous = Some(format!("{name} + 1"));
            last_name = name;
        }
        match count {
            Some(count) => {
                let indent = line_indent(self.source, count.range.start).to_owned();
                // Above the comments that sit on `NUM_ENTRIES`.
                let mut at = self.line_start(count.range.start);
                while at > 0 {
                    let above = self.line_start(at - 1);
                    let line = self.source[above..at].trim_start();
                    if !(line.starts_with("//") || line.starts_with("/*") || line.starts_with('*'))
                    {
                        break;
                    }
                    at = above;
                }
                let block: String = lines.iter().map(|l| format!("{indent}{l}\n")).collect();
                self.edit(id, index, at..at, block);
                let value = count.captures["VALUE"].clone();
                self.edit(id, index, value, format!("{last_name} + 1"));
            }
            None => {
                let indent = line_indent(self.source, last_constant.range.start).to_owned();
                let block: String = lines.iter().map(|l| format!("\n{indent}{l}")).collect();
                let end = last_constant.range.end;
                self.edit(id, index, end..end, block);
            }
        }
        let spelled = &self.source[last_value.range.clone()];
        let qualifier = spelled.rsplit_once('.').map_or(String::new(), |(q, _)| format!("{q}."));
        let listed: Vec<String> =
            entries.iter().map(|e| format!("{qualifier}{}", entry_name(e))).collect();
        let last = last_value.range.clone();
        self.append_to_list(id, index, &last, &listed);
    }

    /// The annotations among the declaration's modifiers, by name.
    fn annotations(&self, found: &Match) -> Vec<(String, Range<usize>)> {
        let Some(modifiers) = found.captures.get("MODIFIERS") else {
            return Vec::new();
        };
        MODIFIER_TOKEN
            .find_iter(&self.source[modifiers.clone()])
            .filter(|t| t.as_str().starts_with('@'))
            .map(|t| {
                let name = t.as_str()[1..].split(|c: char| c == '(' || c.is_whitespace()).next();
                let range = modifiers.start + t.start()..modifiers.start + t.end();
                (name.unwrap_or_default().to_owned(), range)
            })
            .collect()
    }

    fn add_annotation(&mut self, id: NodeId, index: usize, annotation: &str) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let name = annotation[1..]
            .split(|c: char| c == '(' || c.is_whitespace())
            .next()
            .unwrap_or_default();
        if self.annotations(&found).iter().any(|(n, _)| n == name) {
            self.conflict(id, format!("is already annotated `@{name}`"));
            return;
        }
        // On a line of its own, as Java style has it, except on a field.
        let at = found.range.start;
        let text = match self.graph.nodes[id].kind {
            Kind::JavaField => format!("{annotation} "),
            _ => format!("{annotation}\n{}", line_indent(self.source, at)),
        };
        self.edit(id, index, at..at, text);
    }

    fn remove_annotation(&mut self, id: NodeId, index: usize, name: &str) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let wanted = name.split('(').next().unwrap_or(name);
        let Some((_, range)) = self.annotations(&found).into_iter().find(|(n, _)| n == wanted)
        else {
            self.conflict(id, format!("is not annotated `@{wanted}`"));
            return;
        };
        // With the blanks, and the line break and indent, after it.
        let rest = &self.source[range.end..];
        let end = range.end + rest.len() - rest.trim_start().len();
        self.edit(id, index, range.start..end, String::new());
    }

    fn replace_construction(&mut self, id: NodeId, index: usize, with: &str) {
        let sites = self.resolution.bindings.get(&id).cloned().unwrap_or_default();
        for site in sites {
            self.edit(id, index, site, with.to_owned());
        }
    }

    fn plan(&mut self, id: NodeId) {
        let node = &self.graph.nodes[id];
        for (index, action) in node.actions.iter().enumerate() {
            match action {
                Action::SetVisibility(visibility) => self.set_visibility(id, index, visibility),
                Action::AddModifiers(modifiers) => self.add_modifiers(id, index, modifiers),
                Action::DropModifiers(modifiers) => self.drop_modifiers(id, index, modifiers),
                Action::SetExtends(base) => self.set_extends(id, index, base),
                Action::AddImplements(interfaces) => self.add_implements(id, index, interfaces),
                Action::Prepend(code) => self.insert_in_body(id, index, code, true),
                Action::Append(blocks) => {
                    for code in blocks {
                        self.insert_in_body(id, index, code, false);
                    }
                }
                Action::SetValue(value) => self.set_value(id, index, value),
                Action::AddImports(names) => self.add_imports(id, index, names),
                Action::AddAnnotation(annotation) => self.add_annotation(id, index, annotation),
                Action::RemoveAnnotation(name) => self.remove_annotation(id, index, name),
                Action::ReplaceConstruction { with, .. } => {
                    self.replace_construction(id, index, with)
                }
                Action::AddEntries { entries, .. } if node.kind == Kind::JavaEnum => {
                    self.add_enum_constants(id, index, entries)
                }
                Action::AddEntries { entries, .. } => self.add_intdef_entries(id, index, entries),
                Action::RemoveImports(names) => self.remove_imports(id, index, names),
                // Resolved by `text`, once the scopes are bound.
                Action::Regex { .. } => {}
                _ => unreachable!("declare only builds valid Java actions"),
            }
        }
    }
}

pub fn resolve(ast_grep: &AstGrep, graph: &Graph, file: &str, source: &str) -> Result<Resolution> {
    let nodes: Vec<NodeId> = graph
        .file_nodes(file)
        .into_iter()
        .filter(|&id| graph.nodes[id].kind != Kind::Regex)
        .collect();
    let mut rules = vec![
        Rule::new(IMPORTS, json!({"kind": "import_declaration", "inside": {"kind": "program"}})),
        Rule::new(PACKAGE, json!({"kind": "package_declaration"})),
    ];
    for &id in &nodes {
        let node = &graph.nodes[id];
        if node.kind == Kind::JavaImports {
            continue;
        }
        rules.push(scope_rule(graph, id));
        if node.qualifier.is_some() {
            rules.push(params_rule(graph, id));
        }
        if node.kind == Kind::JavaConstructor {
            rules.push(invocation_rule(graph, id));
        }
        if matches!(node.kind, Kind::JavaEnum | Kind::JavaIntDef) {
            rules.push(constants_rule(graph, id));
        }
        if node.kind == Kind::JavaIntDef {
            rules.push(intdef_values_rule(graph, id));
        }
    }
    let found = ast_grep.scan(LANGUAGE, &rules, source)?;
    let mut resolver = Resolver { graph, source, found: &found, resolution: Resolution::default() };
    for &id in &nodes {
        if graph.nodes[id].kind == Kind::JavaImports {
            resolver.resolution.bindings.insert(id, std::iter::once(0..source.len()).collect());
        } else {
            resolver.bind(id);
        }
    }
    for &id in &nodes {
        resolver.plan(id);
    }
    Ok(resolver.resolution)
}

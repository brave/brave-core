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

/// A regex matching `text` whatever whitespace separates its characters.
fn spaced(text: &str) -> String {
    let body: String = text
        .chars()
        .filter(|c| !c.is_whitespace())
        .map(|c| format!("{}\\s*", regex::escape(&c.to_string())))
        .collect();
    format!("^{}$", body.strip_suffix("\\s*").unwrap_or(&body))
}

/// A regex matching `(text)`, whitespace aside.
fn parenthesised(text: &str) -> String {
    let inner = spaced(text);
    format!("^\\(\\s*{}\\s*\\)$", &inner[1..inner.len() - 1])
}

fn statement_kinds() -> Value {
    let kinds = [
        "expression_statement",
        "local_variable_declaration",
        "return_statement",
        "if_statement",
        "for_statement",
        "enhanced_for_statement",
        "while_statement",
        "do_statement",
        "try_statement",
        "try_with_resources_statement",
        "throw_statement",
        "break_statement",
        "continue_statement",
        "yield_statement",
        "switch_expression",
        "synchronized_statement",
        "labeled_statement",
        "assert_statement",
    ];
    json!(kinds.iter().map(|k| json!({"kind": k})).collect::<Vec<_>>())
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
    let within_code = matches!(
        node.kind,
        Kind::JavaAnonymous
            | Kind::JavaConstruction
            | Kind::JavaCall
            | Kind::JavaStatement
            | Kind::JavaCondition
            | Kind::JavaInitialiser
            | Kind::JavaSwitch
    );
    let inside = match node.parent {
        Some(parent) if node.kind == Kind::JavaCase => {
            Some(json!({"kind": "switch_block", "inside": declaration(graph, parent)}))
        }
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
        Kind::JavaCall => {
            let (object, method) = match node.name.rsplit_once('.') {
                Some((object, method)) => (Some(object), method),
                None => (None, node.name.as_str()),
            };
            let mut all = vec![json!({"has": {"field": "name", "regex": exact(method)}})];
            if let Some(object) = object {
                all.push(json!({"has": {"field": "object", "regex": spaced(object)}}));
            }
            if let Some(argument) = &node.qualifier {
                all.push(
                    json!({"has": {"field": "arguments", "has": {"regex": spaced(argument)}}}),
                );
            }
            json!({"kind": "method_invocation", "all": all})
        }
        // By its start: the graph requires a single match.
        Kind::JavaStatement => {
            let text = spaced(&node.name);
            json!({"any": statement_kinds(), "regex": &text[..text.len() - 1]})
        }
        Kind::JavaCondition => json!({
            "kind": "if_statement",
            "has": {"field": "condition", "regex": parenthesised(&node.name)},
        }),
        Kind::JavaInitialiser => json!({
            "kind": "variable_declarator",
            "has": {"field": "name", "regex": exact(&node.name)},
        }),
        Kind::JavaSwitch => json!({
            "kind": "switch_expression",
            "has": {"field": "condition", "regex": parenthesised(&node.name)},
        }),
        Kind::JavaCase => {
            let label = match node.name.as_str() {
                "default" => "^default$".to_owned(),
                label => {
                    let label = spaced(label);
                    let label = &label[1..label.len() - 1];
                    format!(r"^case\s+(?:.*,\s*)?{label}(?:,.*)?$")
                }
            };
            json!({
                "any": [{"kind": "switch_block_statement_group"}, {"kind": "switch_rule"}],
                "has": {"kind": "switch_label", "regex": label},
            })
        }
        Kind::JavaStaticBlock => json!({"kind": "static_initializer"}),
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
        Kind::JavaMethod => json!([
            modifiers,
            optional("body", "BODY"),
            {"has": {"field": "name", "pattern": "$NAME"}},
        ]),
        Kind::JavaConstructor => json!([modifiers, optional("body", "BODY")]),
        Kind::JavaCall => json!([
            {"has": {"field": "name", "pattern": "$NAME"}},
            {"has": {"field": "arguments", "pattern": "$ARGS"}},
            optional("object", "OBJECT"),
        ]),
        Kind::JavaCondition => json!([
            {"has": {"field": "condition", "pattern": "$CONDITION"}},
            optional_capture(
                json!({"field": "consequence", "kind": "block", "pattern": "$BODY"}),
                json!({"field": "consequence", "kind": "block"}),
            ),
        ]),
        Kind::JavaInitialiser => json!([{"has": {
            "field": "value",
            "pattern": "$VALUE",
            "any": [{"kind": "array_initializer"}, {"kind": "method_invocation"}],
            "all": [optional("arguments", "ARGS")],
        }}]),
        Kind::JavaSwitch => json!([{"has": {"field": "body", "pattern": "$BODY"}}]),
        Kind::JavaStaticBlock => json!([{"has": {"kind": "block", "pattern": "$BODY"}}]),
        Kind::JavaStatement | Kind::JavaCase => json!(null),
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
    if let Some(captures) = captures.as_array() {
        // After the declaration's own conditions, if it has any.
        let mut all = rule["all"].as_array().cloned().unwrap_or_default();
        all.extend(captures.iter().cloned());
        rule["all"] = json!(all);
    }
    Rule::new(&format!("node_{id}"), rule)
}

/// The statements holding the call: the innermost is its statement.
fn statement_rule(graph: &Graph, id: NodeId) -> Rule {
    let mut call = declaration(graph, id);
    call["stopBy"] = json!("end");
    Rule::new(&format!("node_{id}_statement"), json!({"any": statement_kinds(), "has": call}))
}

/// The labels of a case, and the cases and labels of a switch.
fn labels_rule(graph: &Graph, id: NodeId) -> Rule {
    Rule::new(
        &format!("node_{id}_labels"),
        json!({"kind": "switch_label", "inside": declaration(graph, id)}),
    )
}

fn groups_rule(graph: &Graph, id: NodeId) -> Rule {
    Rule::new(
        &format!("node_{id}_groups"),
        json!({
            "any": [{"kind": "switch_block_statement_group"}, {"kind": "switch_rule"}],
            "inside": {"kind": "switch_block", "inside": declaration(graph, id)},
        }),
    )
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

/// The elements of the comma-separated list in `region`, each without the
/// blanks and comments around it.
fn list_elements(source: &str, region: Range<usize>) -> Vec<Range<usize>> {
    let bytes = source.as_bytes();
    let mut elements = Vec::new();
    let (mut first, mut last) = (None, 0);
    let mut depth = 0usize;
    let mut i = region.start;
    while i < region.end {
        let c = bytes[i];
        let rest = &source[i..region.end];
        if rest.starts_with("//") {
            i += rest.find('\n').unwrap_or(rest.len());
            continue;
        }
        if rest.starts_with("/*") {
            i += rest.find("*/").map_or(rest.len(), |e| e + 2);
            continue;
        }
        match c {
            b'"' | b'\'' => {
                let mut j = i + 1;
                while j < region.end && bytes[j] != c {
                    j += if bytes[j] == b'\\' { 2 } else { 1 };
                }
                first.get_or_insert(i);
                last = (j + 1).min(region.end);
                i = last;
                continue;
            }
            b'(' | b'[' | b'{' => depth += 1,
            b')' | b']' | b'}' => depth = depth.saturating_sub(1),
            b',' if depth == 0 => {
                if let Some(start) = first.take() {
                    elements.push(start..last);
                }
                i += 1;
                continue;
            }
            _ => {}
        }
        if !c.is_ascii_whitespace() {
            first.get_or_insert(i);
            last = i + 1;
        }
        i += 1;
    }
    if let Some(start) = first {
        elements.push(start..last);
    }
    elements
}

fn collapse(text: &str) -> String {
    text.split_whitespace().collect::<Vec<_>>().join(" ")
}

/// An import as written, ordered as Chromium's google-java-format orders
/// imports: static ones first, then Android's, third parties', Chromium's
/// and Java's, each by name.
#[derive(Clone, Debug, PartialEq, Eq, PartialOrd, Ord)]
struct Import {
    is_static: bool,
    category: u8,
    name: String,
}

impl Import {
    fn parse(spelling: &str) -> Import {
        let spelling = collapse(spelling.trim().trim_start_matches("import").trim_end_matches(';'));
        let (is_static, name) = match spelling.strip_prefix("static ") {
            Some(name) => (true, name.trim().to_owned()),
            None => (false, spelling),
        };
        let starts = |prefixes: &[&str]| prefixes.iter().any(|p| name.starts_with(p));
        let category = if starts(&["android.", "androidx.", "dalvik.", "libcore.", "com.android."])
        {
            0
        } else if starts(&["org.chromium.", "com.google.android.apps.chrome"]) {
            2
        } else if starts(&["java.", "javax."]) {
            3
        } else {
            1
        };
        // `false` sorts first, as static imports do.
        Import { is_static: !is_static, category, name }
    }

    /// The imports a blank line does not separate: of one kind, one
    /// category and one top-level package.
    fn group(&self) -> (bool, u8, &str) {
        (self.is_static, self.category, self.name.split('.').next().unwrap_or_default())
    }

    fn statement(&self) -> String {
        match self.is_static {
            false => format!("import static {};", self.name),
            true => format!("import {};", self.name),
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
                // Matched by its rule.
                Some(_) if node.kind == Kind::JavaCall => true,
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
        type Group = (bool, u8, String);
        let mut insertions: BTreeMap<usize, Vec<(Group, String, bool)>> = BTreeMap::new();
        for import in added {
            let same_group: Vec<&(Import, Range<usize>)> =
                existing.iter().filter(|(e, _)| e.group() == import.group()).collect();
            let at = if let Some((_, range)) = same_group.iter().find(|(e, _)| *e > import) {
                self.line_start(range.start)
            } else if let Some((_, range)) = same_group.last() {
                range.end
            } else if let Some((_, range)) = existing.iter().find(|(e, _)| *e > import) {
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
            let (is_static, category, top) = import.group();
            let group = (is_static, category, top.to_owned());
            insertions.entry(at).or_default().push((group, import.statement(), new_group));
        }
        for (at, lines) in insertions {
            let before = self.source[at..].starts_with("import");
            let mut text = String::new();
            let mut previous: Option<&Group> = None;
            for (group, statement, new_group) in &lines {
                let starts_group = previous != Some(group);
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
                previous = Some(group);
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
            let alone = existing.iter().filter(|(e, _)| e.group() == import.group()).count() == 1;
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

    /// The statement a scope's insertions go around: its own, or for a
    /// call, the innermost statement holding it.
    fn statement_of(&self, id: NodeId) -> Option<Range<usize>> {
        let found = self.single(id)?.range.clone();
        if self.graph.nodes[id].kind != Kind::JavaCall {
            return Some(found);
        }
        self.matches(&format!("node_{id}_statement"))
            .iter()
            .map(|m| m.range.clone())
            .filter(|r| r.start <= found.start && found.end <= r.end)
            .min_by_key(|r| r.end - r.start)
    }

    fn insert_around(&mut self, id: NodeId, index: usize, code: &str, after: bool) {
        let Some(statement) = self.statement_of(id) else {
            if self.single(id).is_some() {
                self.conflict(id, "is not in a statement".to_owned());
            }
            return;
        };
        let indent = line_indent(self.source, statement.start).to_owned();
        let code = indent_lines(code, &indent);
        // Beside the statement, so not within the scope.
        if after {
            self.edit_beside(id, index, statement.end..statement.end, format!("\n{code}"));
        } else {
            let at = self.line_start(statement.start);
            self.edit_beside(id, index, at..at, format!("{code}\n"));
        }
    }

    fn edit_beside(&mut self, id: NodeId, index: usize, range: Range<usize>, text: String) {
        self.edit(id, index, range, text);
        self.resolution.edits.last_mut().expect("just added").within = None;
    }

    fn replace_statement(&mut self, id: NodeId, index: usize, code: Option<&str>) {
        let Some(statement) = self.statement_of(id) else {
            return;
        };
        match code {
            Some(code) => {
                let indent = line_indent(self.source, statement.start).to_owned();
                let code = indent_lines(code, &indent);
                self.edit(id, index, statement, code.trim_start().to_owned());
            }
            // Its lines, when it has them to itself.
            None => {
                let line_start = self.line_start(statement.start);
                let rest = &self.source[statement.end..];
                let line_end = rest.find('\n').map_or(self.source.len(), |e| statement.end + e + 1);
                let alone = !self.follows_code(statement.start)
                    && self.source[statement.end..line_end].trim().is_empty();
                let range = if alone { line_start..line_end } else { statement };
                self.edit_beside(id, index, range, String::new());
            }
        }
    }

    /// Extends the condition with `joint clause`, parenthesising either
    /// side that would otherwise bind differently.
    fn extend_condition(&mut self, id: NodeId, index: usize, joint: &str, clause: &str) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let condition = &found.captures["CONDITION"];
        let inner = condition.start + 1..condition.end - 1;
        let existing = self.source[inner.clone()].trim();
        let loose =
            |text: &str, joint: &str| text.contains('?') || (joint == "&&" && text.contains("||"));
        let clause = if loose(clause, joint) { format!("({clause})") } else { clause.to_owned() };
        if loose(existing, joint) {
            self.edit(id, index, inner, format!("({existing}) {joint} {clause}"));
        } else {
            let end = inner.start + self.source[inner.clone()].trim_end().len();
            self.edit(id, index, end..end, format!(" {joint} {clause}"));
        }
    }

    fn add_argument(&mut self, id: NodeId, index: usize, argument: &str) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let args = &found.captures["ARGS"];
        let close = args.end - 1;
        let empty = self.source[args.start + 1..close].trim().is_empty();
        let text = if empty { argument.to_owned() } else { format!(", {argument}") };
        let at = if empty { args.start + 1 } else { close };
        self.edit(id, index, at..close.max(at), text);
    }

    fn replace_callee(&mut self, id: NodeId, index: usize, callee: &str) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let name = found.captures["NAME"].clone();
        let start = match (self.graph.nodes[id].name.contains('.'), found.captures.get("OBJECT")) {
            (true, Some(object)) => object.start,
            _ => name.start,
        };
        self.edit(id, index, start..name.end, callee.to_owned());
    }

    /// The span of the initialiser's elements: within its braces or its
    /// call's parentheses.
    fn initialiser_region(&self, found: &Match) -> Range<usize> {
        let list = found.captures.get("ARGS").unwrap_or(&found.captures["VALUE"]);
        list.start + 1..list.end - 1
    }

    fn append_elements(&mut self, id: NodeId, index: usize, added: &[String]) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let region = self.initialiser_region(&found);
        let removed: Vec<String> = self.graph.nodes[id]
            .actions
            .iter()
            .filter_map(|a| match a {
                Action::RemoveElements(names) => Some(names.iter().map(|n| collapse(n))),
                _ => None,
            })
            .flatten()
            .collect();
        // After the last element, removed or not, as removing one takes the
        // comma before it; at the start if none remains.
        let elements = list_elements(self.source, region.clone());
        let kept = elements.iter().any(|e| !removed.contains(&collapse(&self.source[e.clone()])));
        match elements.last() {
            Some(last) if kept => {
                let last = last.clone();
                self.append_to_list(id, index, &last, added);
            }
            _ => self.edit(id, index, region.start..region.start, added.join(", ")),
        }
    }

    fn replace_elements(&mut self, id: NodeId, index: usize, replaced: &[(String, String)]) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let elements = list_elements(self.source, self.initialiser_region(&found));
        for (old, new) in replaced {
            let wanted = collapse(old);
            match elements.iter().find(|e| collapse(&self.source[(*e).clone()]) == wanted) {
                Some(element) => self.edit(id, index, element.clone(), new.clone()),
                None => self.conflict(id, format!("has no element `{wanted}`")),
            }
        }
    }

    fn remove_elements(&mut self, id: NodeId, index: usize, names: &[String]) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let elements = list_elements(self.source, self.initialiser_region(&found));
        for name in names {
            let wanted = collapse(name);
            let Some(position) =
                elements.iter().position(|e| collapse(&self.source[e.clone()]) == wanted)
            else {
                self.conflict(id, format!("has no element `{wanted}`"));
                continue;
            };
            // With the comma and what lies between it and the previous
            // element, so neighbours removed together do not overlap; the
            // first takes the comma after it instead.
            let range = match (position.checked_sub(1), elements.get(position + 1)) {
                (Some(previous), _) => elements[previous].end..elements[position].end,
                (None, Some(next)) => elements[position].start..next.start,
                (None, None) => elements[position].clone(),
            };
            self.edit(id, index, range, String::new());
        }
    }

    /// The cases, ahead of `default` or after the last, written as the
    /// switch's cases are: with `:` and a label per line, or with `->`.
    fn add_cases(&mut self, id: NodeId, index: usize, cases: &[(String, String)]) {
        if self.single(id).is_none() {
            return;
        }
        let groups = self.within(id, "groups");
        let Some(first) = groups.first() else {
            self.conflict(id, "has no cases to add to".to_owned());
            return;
        };
        let arrow = Regex::new(r"^(?:case\b[^:]*?|default)\s*->")
            .expect("valid")
            .is_match(&self.source[first.range.clone()]);
        let label_indent = line_indent(self.source, first.range.start).to_owned();
        let body_indent = groups
            .iter()
            .find_map(|g| {
                let text = &self.source[g.range.clone()];
                text.lines()
                    .nth(1)
                    .filter(|l| !l.trim().is_empty())
                    .map(|l| l[..l.len() - l.trim_start().len()].to_owned())
            })
            .unwrap_or_else(|| format!("{label_indent}    "));
        let mut blocks = Vec::new();
        for (labels, body) in cases {
            let labels: Vec<&str> = labels.split(',').map(str::trim).collect();
            blocks.push(if arrow {
                let body = body.trim();
                if body.lines().count() == 1 {
                    format!("{label_indent}case {} -> {body}", labels.join(", "))
                } else {
                    format!(
                        "{label_indent}case {} -> {{\n{}\n{label_indent}}}",
                        labels.join(", "),
                        indent_lines(body, &body_indent)
                    )
                }
            } else {
                let heads: Vec<String> =
                    labels.iter().map(|l| format!("{label_indent}case {l}:")).collect();
                format!("{}\n{}", heads.join("\n"), indent_lines(body, &body_indent))
            });
        }
        let default = groups.iter().find(|g| self.source[g.range.clone()].starts_with("default"));
        match default {
            Some(default) => {
                let at = self.line_start(default.range.start);
                let text: String = blocks.iter().map(|b| format!("{b}\n")).collect();
                self.edit(id, index, at..at, text);
            }
            None => {
                let end = groups.last().expect("not empty").range.end;
                let text: String = blocks.iter().map(|b| format!("\n{b}")).collect();
                self.edit(id, index, end..end, text);
            }
        }
    }

    /// Labels after the case's last, on lines of their own or, for an
    /// arrow case, in its list.
    fn add_labels(&mut self, id: NodeId, index: usize, labels: &[String]) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let Some(last) = self.within(id, "labels").last().map(|l| l.range.clone()) else {
            return;
        };
        let rest = &self.source[last.end..found.range.end];
        let blanks = rest.len() - rest.trim_start().len();
        if rest[blanks..].starts_with(':') {
            let at = last.end + blanks + 1;
            let indent = line_indent(self.source, last.start);
            let text: String = labels.iter().map(|l| format!("\n{indent}case {l}:")).collect();
            self.edit(id, index, at..at, text);
        } else {
            let text: String = labels.iter().map(|l| format!(", {l}")).collect();
            self.edit(id, index, last.end..last.end, text);
        }
    }

    /// Statements after the case's labels.
    fn prepend_case(&mut self, id: NodeId, index: usize, code: &str) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let Some(label) = self.within(id, "labels").last().map(|l| l.range.end) else {
            return;
        };
        let rest = &self.source[label..found.range.end];
        let blanks = rest.len() - rest.trim_start().len();
        if !rest[blanks..].starts_with(':') {
            self.conflict(id, "is an arrow case, with no statements to prepend to".to_owned());
            return;
        }
        let at = label + blanks + 1;
        let label_indent = line_indent(self.source, found.range.start);
        let indent = self.source[at..found.range.end]
            .lines()
            .nth(1)
            .filter(|l| !l.trim().is_empty() && !l.trim_start().starts_with("case "))
            .map(|l| l[..l.len() - l.trim_start().len()].to_owned())
            .unwrap_or_else(|| format!("{label_indent}    "));
        self.edit(id, index, at..at, format!("\n{}", indent_lines(code, &indent)));
    }

    /// A method with the original's signature and `wrapper` as its body,
    /// ahead of the original, renamed and given `visibility` if any.
    fn rename_to_impl(
        &mut self,
        id: NodeId,
        index: usize,
        name: &str,
        wrapper: &str,
        visibility: Option<&str>,
    ) {
        let Some(found) = self.single(id).cloned() else {
            return;
        };
        let Some(body) = found.captures.get("BODY").cloned() else {
            self.conflict(id, "has no body".to_owned());
            return;
        };
        let head_start = self
            .annotations(&found)
            .last()
            .map(|(_, r)| {
                let rest = &self.source[r.end..];
                r.end + rest.len() - rest.trim_start().len()
            })
            .unwrap_or(found.range.start);
        let method_name = found.captures["NAME"].clone();
        let keywords: Vec<(String, Range<usize>)> =
            self.keywords(&found).into_iter().filter(|(_, r)| r.start >= head_start).collect();
        // The impl's head: the original's, renamed, with its new access.
        let mut pieces: Vec<(Range<usize>, String)> = vec![(method_name, name.to_owned())];
        if let Some(visibility) = visibility {
            let current = keywords.iter().find(|(k, _)| VISIBILITY.contains(&k.as_str()));
            match (current, visibility) {
                (Some((_, range)), "package") => {
                    pieces.push((self.with_blanks(range), String::new()))
                }
                (Some((_, range)), v) => pieces.push((range.clone(), v.to_owned())),
                (None, "package") => {}
                (None, v) => pieces.push((head_start..head_start, format!("{v} "))),
            }
        }
        pieces.sort_by_key(|(r, _)| std::cmp::Reverse(r.start));
        let mut head = self.source[head_start..body.start].to_owned();
        for (range, text) in pieces {
            head.replace_range(range.start - head_start..range.end - head_start, &text);
        }
        let outer = line_indent(self.source, found.range.start).to_owned();
        let indent = self.inner_indent(&body).unwrap_or_else(|| format!("{outer}    "));
        let at = body.start + 1;
        let text = format!("\n{}\n{outer}}}\n\n{outer}{head}{{", indent_lines(wrapper, &indent));
        self.edit(id, index, at..at, text);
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
                Action::Prepend(code) if node.kind == Kind::JavaCase => {
                    self.prepend_case(id, index, code)
                }
                Action::Prepend(code) => self.insert_in_body(id, index, code, true),
                Action::InsertBefore(code) => self.insert_around(id, index, code, false),
                Action::InsertAfter(code) => self.insert_around(id, index, code, true),
                Action::ReplaceStatement(code) => self.replace_statement(id, index, Some(code)),
                Action::Remove => self.replace_statement(id, index, None),
                Action::AddOr(clause) => self.extend_condition(id, index, "||", clause),
                Action::AddAnd(clause) => self.extend_condition(id, index, "&&", clause),
                Action::AddArgument(argument) => self.add_argument(id, index, argument),
                Action::ReplaceCallee(callee) => self.replace_callee(id, index, callee),
                Action::AppendElements(added) => self.append_elements(id, index, added),
                Action::RemoveElements(names) => self.remove_elements(id, index, names),
                Action::ReplaceElements(replaced) => self.replace_elements(id, index, replaced),
                Action::AddCases(cases) => self.add_cases(id, index, cases),
                Action::AddLabels(labels) => self.add_labels(id, index, labels),
                Action::RenameToImpl { name, wrapper, visibility } => {
                    self.rename_to_impl(id, index, name, wrapper, visibility.as_deref())
                }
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
        match node.kind {
            Kind::JavaCall => rules.push(statement_rule(graph, id)),
            Kind::JavaCase => rules.push(labels_rule(graph, id)),
            Kind::JavaSwitch => rules.push(groups_rule(graph, id)),
            _ => {}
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

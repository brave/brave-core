// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Java vocabulary: bindings and edits, recorded on the graph.

use std::collections::BTreeMap;
use std::sync::LazyLock;

use anyhow::Result;
use regex::Regex;
use serde_json::{json, Value};

use crate::conflict::Conflict;
use crate::ast_grep::{AstGrep, Match, Rule};
use crate::code::{append_to_list, body_insertion, collapse, extended_condition, inner_indent, list_elements, parenthesised, removal, spaced};
use crate::decl::{Action, Code, Kind};
use crate::lines::{line_indent, line_start};
use crate::graph::{ActionId, Graph, NodeId, Resolution};
use crate::language::Language;
use crate::resolver::{aux_rule_id, rule_id, List, Resolver};
use crate::span::Span;

const LANGUAGE: Language = Language::Java;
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
        Some(parent) if node.kind == Kind::JavaAnnotation => {
            Some(json!({"kind": "modifiers", "inside": declaration(graph, parent)}))
        }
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
        Kind::JavaAnnotation => json!({
            "any": [{"kind": "marker_annotation"}, {"kind": "annotation"}],
            "has": {"field": "name", "regex": exact(&node.name)},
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
        Kind::JavaConstruction | Kind::JavaAnnotation => json!(null),
        _ => unreachable!("only Java declarations have a scope rule"),
    };
    if let Some(captures) = captures.as_array() {
        // After the declaration's own conditions, if it has any.
        let mut all = rule["all"].as_array().cloned().unwrap_or_default();
        all.extend(captures.iter().cloned());
        rule["all"] = json!(all);
    }
    Rule::new(&rule_id(graph, id), rule)
}

/// The statements holding the call: the innermost is its statement.
fn statement_rule(graph: &Graph, id: NodeId) -> Rule {
    let mut call = declaration(graph, id);
    call["stopBy"] = json!("end");
    Rule::new(&aux_rule_id(graph, id, "statement"), json!({"any": statement_kinds(), "has": call}))
}

/// The labels of a case, and the cases and labels of a switch.
fn labels_rule(graph: &Graph, id: NodeId) -> Rule {
    Rule::new(
        &aux_rule_id(graph, id, "labels"),
        json!({"kind": "switch_label", "inside": declaration(graph, id)}),
    )
}

fn groups_rule(graph: &Graph, id: NodeId) -> Rule {
    Rule::new(
        &aux_rule_id(graph, id, "groups"),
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
    Rule::new(&aux_rule_id(graph, id, "constants"), rule)
}

/// The values an `@IntDef` lists, and comments among them.
fn intdef_values_rule(graph: &Graph, id: NodeId) -> Rule {
    Rule::new(
        &aux_rule_id(graph, id, "values"),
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
        &aux_rule_id(graph, id, "params"),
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
        &aux_rule_id(graph, id, "invocation"),
        json!({
            "kind": "explicit_constructor_invocation",
            "inside": {"kind": "constructor_body", "inside": declaration(graph, id)},
        }),
    )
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

/// A parameter's type as written, `String...` for varargs.
fn param_type(source: &str, param: &Match) -> String {
    match param.captures.get("TYPE") {
        Some(range) => collapse(&source[*range]),
        None => {
            let text = &source[param.range];
            collapse(text.rsplit_once(char::is_whitespace).map_or(text, |(ty, _)| ty))
        }
    }
}

/// The Java side of resolving a file.
struct Java<'a> {
    ast_grep: &'a AstGrep,
    r: Resolver<'a>,
}

impl<'a> Java<'a> {
    /// Binds the node to its rule's matches that its qualifier, if it has
    /// one, tells apart: an overload by its parameters' types, an anonymous
    /// class by its arguments.
    fn bind(&mut self, id: NodeId) {
        let node = &self.r.graph.nodes[id];
        let source = self.r.source;
        let params = self.r.matches(&aux_rule_id(self.r.graph, id, "params"));
        self.r.bind(id, |m| match &node.qualifier {
            None => true,
            // Matched by its rule.
            Some(_) if node.kind == Kind::JavaCall => true,
            Some(wanted) if node.kind == Kind::JavaAnonymous => {
                let args = &source[m.captures["ARGS"]];
                collapse(args.trim_start_matches('(').trim_end_matches(')')) == *wanted
            }
            Some(wanted) => {
                let types: Vec<String> = params
                    .iter()
                    .filter(|p| m.range.contains(p.range))
                    .map(|p| param_type(source, p))
                    .collect();
                types.join(", ") == *wanted
            }
        });
    }

    /// The keywords among the declaration's modifiers, with their spans.
    fn keywords(&self, found: &Match) -> Vec<(String, Span)> {
        let Some(modifiers) = found.captures.get("MODIFIERS") else {
            return Vec::new();
        };
        MODIFIER_TOKEN
            .find_iter(&self.r.source[*modifiers])
            .filter(|t| !t.as_str().starts_with('@'))
            .map(|t| {
                (t.as_str().to_owned(), Span::from(t.range()).shifted(modifiers.start))
            })
            .collect()
    }

    /// Where the declaration's first token past its modifiers starts.
    fn after_modifiers(&self, found: &Match) -> usize {
        match found.captures.get("MODIFIERS") {
            Some(modifiers) => {
                let rest = &self.r.source[modifiers.end..];
                modifiers.end + rest.len() - rest.trim_start().len()
            }
            None => found.range.start,
        }
    }

    /// The span of a keyword and the blanks after it.
    fn with_blanks(&self, range: &Span) -> Span {
        let rest = &self.r.source[range.end..];
        Span::new(range.start, range.end + rest.len() - rest.trim_start_matches([' ', '\t']).len())
    }

    fn set_visibility(&mut self, act: ActionId, visibility: &str) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        let keywords = self.keywords(found);
        let current = keywords.iter().find(|(k, _)| VISIBILITY.contains(&k.as_str()));
        match (current, visibility) {
            (Some((k, _)), v) if k == v => self.r.conflict(act.node, Conflict::AlreadyIs(v.to_owned())),
            (None, "package") => self.r.conflict(act.node, Conflict::AlreadyPackagePrivate),
            (Some((_, range)), "package") => {
                let range = self.with_blanks(range);
                self.r.edit(act, range, String::new());
            }
            (Some((_, range)), v) => self.r.edit(act, *range, v.to_owned()),
            (None, v) => {
                let at =
                    keywords.first().map_or_else(|| self.after_modifiers(found), |(_, r)| r.start);
                self.r.edit(act, Span::empty(at), format!("{v} "));
            }
        }
    }

    fn add_modifiers(&mut self, act: ActionId, modifiers: &[String]) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        let keywords = self.keywords(found);
        let rank = |m: &str| ORDER.iter().position(|o| *o == m).unwrap_or(ORDER.len());
        let mut sorted: Vec<&String> = modifiers.iter().collect();
        sorted.sort_by_key(|m| rank(m));
        for modifier in sorted {
            if keywords.iter().any(|(k, _)| k == modifier) {
                self.r.conflict(act.node, Conflict::AlreadyIs(modifier.to_string()));
                continue;
            }
            let (at, text) = match keywords.iter().find(|(k, _)| rank(k) > rank(modifier)) {
                Some((_, range)) => (range.start, format!("{modifier} ")),
                None => match keywords.last() {
                    Some((_, range)) => (range.end, format!(" {modifier}")),
                    None => (self.after_modifiers(found), format!("{modifier} ")),
                },
            };
            self.r.edit(act, Span::empty(at), text);
        }
    }

    fn drop_modifiers(&mut self, act: ActionId, modifiers: &[String]) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        let keywords = self.keywords(found);
        for modifier in modifiers {
            match keywords.iter().find(|(k, _)| k == modifier) {
                Some((_, range)) => {
                    let range = self.with_blanks(range);
                    self.r.edit(act, range, String::new());
                }
                None => self.r.conflict(act.node, Conflict::IsNot(modifier.to_string())),
            }
        }
    }

    /// Where a type's head ends: after its name and type parameters.
    fn head_end(found: &Match) -> usize {
        let name = &found.captures["NAME"];
        found.captures.get("TYPE_PARAMETERS").map_or(name.end, |t| t.end)
    }

    fn set_extends(&mut self, act: ActionId, base: &str) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        match found.captures.get("SUPER") {
            Some(superclass) => {
                let text = &self.r.source[*superclass];
                let named = text.trim_start_matches("extends");
                let start = superclass.start + text.len() - named.trim_start().len();
                self.r.edit(act, Span::new(start, superclass.end), base.to_owned());
            }
            None => {
                let at = Self::head_end(found);
                self.r.edit(act, Span::empty(at), format!(" extends {base}"));
            }
        }
    }

    fn add_implements(&mut self, act: ActionId, interfaces: &[String]) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        let list = interfaces.join(", ");
        match found.captures.get("INTERFACES") {
            Some(existing) => self.r.edit(act, Span::empty(existing.end), format!(", {list}")),
            None => {
                let at =
                    found.captures.get("SUPER").map_or_else(|| Self::head_end(found), |s| s.end);
                self.r.edit(act, Span::empty(at), format!(" implements {list}"));
            }
        }
    }

    /// Code into the body of `found`: `at_start`, after the `{` (and a
    /// constructor's `super(...)`), or at its end. A blank line the code
    /// opens or ends with sets it apart.
    fn insert_in_body(&mut self, act: ActionId, code: &Code, at_start: bool) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        let Some(body) = found.captures.get("BODY").copied() else {
            self.r.conflict(act.node, Conflict::NoBody);
            return;
        };
        let start = at_start.then(|| {
            self.r.matches(&aux_rule_id(self.r.graph, act.node, "invocation"))
                .iter()
                .find(|m| body.contains(m.range))
                .map_or(body.start + 1, |m| m.range.end)
        });
        let (range, text) =
            body_insertion(self.r.source, found.range.start, body, code, start, "    ");
        self.r.edit(act, range, text);
    }

    fn set_value(&mut self, act: ActionId, value: &str) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        match found.captures.get("VALUE") {
            Some(existing) => self.r.edit(act, *existing, value.to_owned()),
            None => {
                let end = found.captures["DECLARATOR"].end;
                self.r.edit(act, Span::empty(end), format!(" = {value}"));
            }
        }
    }

    fn existing_imports(&self) -> Vec<(Import, Span)> {
        self.r.matches(IMPORTS)
            .iter()
            .map(|m| (Import::parse(&self.r.source[m.range]), m.range))
            .collect()
    }

    /// Each import where google-java-format orders it: among its group, or
    /// as a group of its own, set apart by blank lines.
    fn add_imports(&mut self, act: ActionId, names: &[String]) {
        let removed: Vec<Import> = self.r.graph.nodes[act.node]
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
            self.r.conflict(act.node, Conflict::AlreadyImported(import.statement()));
            return;
        }
        // Placed among the imports that remain.
        let existing: Vec<(Import, Span)> =
            all.into_iter().filter(|(e, _)| !removed.contains(e)).collect();
        let mut added: Vec<Import> = Vec::new();
        for name in names {
            let import = Import::parse(name);
            if added.contains(&import) {
                self.r.conflict(act.node, Conflict::AlreadyImported(import.statement()));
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
            let same_group: Vec<&(Import, Span)> =
                existing.iter().filter(|(e, _)| e.group() == import.group()).collect();
            let at = if let Some((_, range)) = same_group.iter().find(|(e, _)| *e > import) {
                line_start(self.r.source, range.start)
            } else if let Some((_, range)) = same_group.last() {
                range.end
            } else if let Some((_, range)) = existing.iter().find(|(e, _)| *e > import) {
                line_start(self.r.source, range.start)
            } else if let Some((_, range)) = existing.last() {
                range.end
            } else if let Some(package) = self.r.matches(PACKAGE).first() {
                package.range.end
            } else {
                self.r.conflict(act.node, Conflict::NoPackageOrImports);
                return;
            };
            let new_group = same_group.is_empty();
            let (is_static, category, top) = import.group();
            let group = (is_static, category, top.to_owned());
            insertions.entry(at).or_default().push((group, import.statement(), new_group));
        }
        for (at, lines) in insertions {
            let before = self.r.source[at..].starts_with("import");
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
            self.r.edit(act, Span::empty(at), text);
        }
    }

    fn remove_imports(&mut self, act: ActionId, names: &[String]) {
        let existing = self.existing_imports();
        for name in names {
            let import = Import::parse(name);
            let Some(position) = existing.iter().position(|(e, _)| *e == import) else {
                self.r.conflict(act.node, Conflict::NotImported(import.statement()));
                continue;
            };
            let range = &existing[position].1;
            let start = line_start(self.r.source, range.start);
            let mut end = (range.end + 1).min(self.r.source.len());
            // The last of its group takes a blank line around it along.
            let alone = existing.iter().filter(|(e, _)| e.group() == import.group()).count() == 1;
            if alone && self.r.source[end..].starts_with('\n') {
                end += 1;
            }
            self.r.edit(act, Span::new(start, end), String::new());
        }
    }

    fn add_enum_constants(&mut self, act: ActionId, entries: &[String]) {
        let constants = self.r.within(act.node, "constants");
        let Some(last) = constants.last().map(|m| m.range) else {
            if self.r.single(act.node).is_some() {
                self.r.conflict(act.node, Conflict::NoConstants);
            }
            return;
        };
        let (range, text) = append_to_list(self.r.source, last, entries);
        self.r.edit(act, range, text);
    }

    /// The constants, each taking `NUM_ENTRIES`'s value onwards if there is
    /// one, which then follows them; and their `@IntDef` values.
    fn add_intdef_entries(&mut self, act: ActionId, entries: &[String]) {
        if self.r.single(act.node).is_none() {
            return;
        }
        let source = self.r.source;
        let constants = self.r.within(act.node, "constants");
        let text = |m: &Match, capture: &str| source[m.captures[capture]].to_owned();
        let values: Vec<&Match> = self
            .r
            .within(act.node, "values")
            .into_iter()
            .filter(|m| {
                let value = &source[m.range];
                !value.starts_with("//") && !value.starts_with("/*")
            })
            .collect();
        let (Some(last_constant), Some(last_value)) = (constants.last(), values.last()) else {
            self.r.conflict(act.node, Conflict::NoConstantsOrIntDef);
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
                let indent = line_indent(self.r.source, count.range.start).to_owned();
                // Above the comments that sit on `NUM_ENTRIES`.
                let mut at = line_start(self.r.source, count.range.start);
                while at > 0 {
                    let above = line_start(self.r.source, at - 1);
                    let line = self.r.source[above..at].trim_start();
                    if !(line.starts_with("//") || line.starts_with("/*") || line.starts_with('*'))
                    {
                        break;
                    }
                    at = above;
                }
                let block: String = lines.iter().map(|l| format!("{indent}{l}\n")).collect();
                self.r.edit(act, Span::empty(at), block);
                let value = count.captures["VALUE"];
                self.r.edit(act, value, format!("{last_name} + 1"));
            }
            None => {
                let indent = line_indent(self.r.source, last_constant.range.start).to_owned();
                let block: String = lines.iter().map(|l| format!("\n{indent}{l}")).collect();
                let end = last_constant.range.end;
                self.r.edit(act, Span::empty(end), block);
            }
        }
        let spelled = &self.r.source[last_value.range];
        let qualifier = spelled.rsplit_once('.').map_or(String::new(), |(q, _)| format!("{q}."));
        let listed: Vec<String> =
            entries.iter().map(|e| format!("{qualifier}{}", entry_name(e))).collect();
        // Ahead of `NUM_ENTRIES` if the list holds it, as the constants are.
        let counted = values.iter().find(|v| {
            let value = &self.r.source[v.range];
            value.rsplit('.').next() == Some("NUM_ENTRIES")
        });
        match counted {
            Some(count) => {
                let start = count.range.start;
                let own_line = self.r.source[line_start(self.r.source, start)..start].trim().is_empty();
                let text: String = match own_line {
                    true => {
                        let indent = line_indent(self.r.source, start).to_owned();
                        listed.iter().map(|v| format!("{v},\n{indent}")).collect()
                    }
                    false => listed.iter().map(|v| format!("{v}, ")).collect(),
                };
                self.r.edit(act, Span::empty(start), text);
            }
            None => {
                let (range, text) = append_to_list(self.r.source, last_value.range, &listed);
                self.r.edit(act, range, text);
            }
        }
    }

    /// The annotations among the declaration's modifiers, by name.
    fn annotations(&self, found: &Match) -> Vec<(String, Span)> {
        let Some(modifiers) = found.captures.get("MODIFIERS") else {
            return Vec::new();
        };
        MODIFIER_TOKEN
            .find_iter(&self.r.source[*modifiers])
            .filter(|t| t.as_str().starts_with('@'))
            .map(|t| {
                let name = t.as_str()[1..].split(|c: char| c == '(' || c.is_whitespace()).next();
                let range = Span::from(t.range()).shifted(modifiers.start);
                (name.unwrap_or_default().to_owned(), range)
            })
            .collect()
    }

    fn add_annotation(&mut self, act: ActionId, annotation: &str) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        let name = annotation[1..]
            .split(|c: char| c == '(' || c.is_whitespace())
            .next()
            .unwrap_or_default();
        if self.annotations(found).iter().any(|(n, _)| n == name) {
            self.r.conflict(act.node, Conflict::AlreadyAnnotated(name.to_string()));
            return;
        }
        // On a line of its own, as Java style has it, except on a field.
        let at = found.range.start;
        let text = match self.r.graph.nodes[act.node].kind {
            Kind::JavaField => format!("{annotation} "),
            _ => format!("{annotation}\n{}", line_indent(self.r.source, at)),
        };
        self.r.edit(act, Span::empty(at), text);
    }

    fn remove_annotation(&mut self, act: ActionId, name: &str) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        let wanted = name.split('(').next().unwrap_or(name);
        let Some((_, range)) = self.annotations(found).into_iter().find(|(n, _)| n == wanted)
        else {
            self.r.conflict(act.node, Conflict::NotAnnotated(wanted.to_string()));
            return;
        };
        // With the blanks, and the line break and indent, after it.
        let rest = &self.r.source[range.end..];
        let end = range.end + rest.len() - rest.trim_start().len();
        self.r.edit(act, Span::new(range.start, end), String::new());
    }

    fn replace_construction(&mut self, act: ActionId, with: &str) {
        let sites = self.r.resolution.bindings.get(&act.node).cloned().unwrap_or_default();
        for site in sites {
            self.r.edit(act, site, with.to_owned());
        }
    }

    /// The annotation, with its line if it has one to itself, or with the
    /// blanks after it.
    fn remove_annotation_scope(&mut self, act: ActionId) {
        let Some(found) = self.r.single(act.node).map(|m| m.range) else {
            return;
        };
        let lines = removal(self.r.source, found);
        let range = if lines != found {
            lines
        } else {
            let rest = &self.r.source[found.end..];
            Span::new(found.start, found.end + rest.len() - rest.trim_start().len())
        };
        self.r.edit_beside(act, range, String::new());
    }

    fn extend_condition(&mut self, act: ActionId, joint: &str, clause: &str) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        let (range, text) =
            extended_condition(self.r.source, found.captures["CONDITION"], joint, clause);
        self.r.edit(act, range, text);
    }

    fn add_argument(&mut self, act: ActionId, argument: &str) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        let args = &found.captures["ARGS"];
        let close = args.end - 1;
        let empty = self.r.source[args.start + 1..close].trim().is_empty();
        let text = if empty { argument.to_owned() } else { format!(", {argument}") };
        let at = if empty { args.start + 1 } else { close };
        self.r.edit(act, Span::new(at, close.max(at)), text);
    }

    fn replace_callee(&mut self, act: ActionId, callee: &str) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        let name = found.captures["NAME"];
        let start = match (self.r.graph.nodes[act.node].name.contains('.'), found.captures.get("OBJECT")) {
            (true, Some(object)) => object.start,
            _ => name.start,
        };
        self.r.edit(act, Span::new(start, name.end), callee.to_owned());
    }

    /// Cases, as code in the switch's style, at the top of the switch.
    fn add_cases(&mut self, act: ActionId, blocks: &[Code]) -> Result<()> {
        if self.r.single(act.node).is_none() {
            return Ok(());
        }
        let groups = self.r.within(act.node, "groups");
        let Some(first) = groups.first() else {
            self.r.conflict(act.node, Conflict::NoCases);
            return Ok(());
        };
        let arrow = Regex::new(r"^(?:case\b[^:]*?|default)\s*->")
            .expect("valid")
            .is_match(&self.r.source[first.range]);
        let label_indent = line_indent(self.r.source, first.range.start).to_owned();
        let labels: Vec<Vec<String>> =
            groups.iter().map(|g| crate::cases::labels_of(&self.r.source[g.range])).collect();
        let mut text = Vec::new();
        for block in blocks {
            let cases = match crate::cases::parse(self.ast_grep, LANGUAGE, block.as_str())? {
                Ok(cases) => cases,
                Err(problem) => {
                    self.r.conflict(act.node, problem);
                    return Ok(());
                }
            };
            if cases.arrow != arrow {
                self.r.conflict(act.node, Conflict::CaseStyle { arrow });
                return Ok(());
            }
            if let Some(present) =
                cases.labels.iter().find(|l| labels.iter().flatten().any(|e| e == *l))
            {
                self.r.conflict(act.node, Conflict::AlreadyHasCase(present.clone()));
                return Ok(());
            }
            if cases.falls_through {
                self.r.conflict(act.node, Conflict::LabelsWithoutStatements);
                return Ok(());
            }
            text.push(block.indented(&label_indent));
        }
        // At the top, where no case falls into them.
        let at = line_start(self.r.source, first.range.start);
        let text: String = text.iter().map(|b| format!("{b}\n")).collect();
        self.r.edit(act, Span::empty(at), text);
        Ok(())
    }

    /// Labels after the case's last, on lines of their own or, for an
    /// arrow case, in its list.
    fn add_labels(&mut self, act: ActionId, labels: &[String]) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        let Some(last) = self.r.within(act.node, "labels").last().map(|l| l.range) else {
            return;
        };
        let rest = &self.r.source[last.end..found.range.end];
        let blanks = rest.len() - rest.trim_start().len();
        if rest[blanks..].starts_with(':') {
            let at = last.end + blanks + 1;
            let indent = line_indent(self.r.source, last.start);
            let text: String = labels.iter().map(|l| format!("\n{indent}case {l}:")).collect();
            self.r.edit(act, Span::empty(at), text);
        } else {
            let text: String = labels.iter().map(|l| format!(", {l}")).collect();
            self.r.edit(act, Span::empty(last.end), text);
        }
    }

    /// Statements after the case's labels.
    fn prepend_case(&mut self, act: ActionId, code: &Code) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        let Some(label) = self.r.within(act.node, "labels").last().map(|l| l.range.end) else {
            return;
        };
        let rest = &self.r.source[label..found.range.end];
        let blanks = rest.len() - rest.trim_start().len();
        if !rest[blanks..].starts_with(':') {
            self.r.conflict(act.node, Conflict::ArrowCase);
            return;
        }
        let at = label + blanks + 1;
        let label_indent = line_indent(self.r.source, found.range.start);
        let indent = self.r.source[at..found.range.end]
            .lines()
            .nth(1)
            .filter(|l| !l.trim().is_empty() && !l.trim_start().starts_with("case "))
            .map(|l| l[..l.len() - l.trim_start().len()].to_owned())
            .unwrap_or_else(|| format!("{label_indent}    "));
        self.r.edit(act, Span::empty(at), format!("\n{}", code.indented(&indent)));
    }

    /// A method with the original's signature and `wrapper` as its body,
    /// ahead of the original, renamed and given `visibility` if any.
    fn rename_to_impl(
        &mut self,
        act: ActionId,
        name: &str,
        wrapper: &Code,
        visibility: Option<&str>,
    ) {
        let Some(found) = self.r.single(act.node) else {
            return;
        };
        let Some(body) = found.captures.get("BODY").copied() else {
            self.r.conflict(act.node, Conflict::NoBody);
            return;
        };
        let head_start = self
            .annotations(found)
            .last()
            .map(|(_, r)| {
                let rest = &self.r.source[r.end..];
                r.end + rest.len() - rest.trim_start().len()
            })
            .unwrap_or(found.range.start);
        let method_name = found.captures["NAME"];
        let keywords: Vec<(String, Span)> =
            self.keywords(found).into_iter().filter(|(_, r)| r.start >= head_start).collect();
        // The impl's head: the original's, renamed, with its new access.
        let mut pieces: Vec<(Span, String)> = vec![(method_name, name.to_owned())];
        if let Some(visibility) = visibility {
            let current = keywords.iter().find(|(k, _)| VISIBILITY.contains(&k.as_str()));
            match (current, visibility) {
                (Some((_, range)), "package") => {
                    pieces.push((self.with_blanks(range), String::new()))
                }
                (Some((_, range)), v) => pieces.push((*range, v.to_owned())),
                (None, "package") => {}
                (None, v) => pieces.push((Span::empty(head_start), format!("{v} "))),
            }
        }
        pieces.sort_by_key(|(r, _)| std::cmp::Reverse(r.start));
        let mut head = self.r.source[head_start..body.start].to_owned();
        for (range, text) in pieces {
            head.replace_range(range.start - head_start..range.end - head_start, &text);
        }
        let outer = line_indent(self.r.source, found.range.start).to_owned();
        let indent = inner_indent(self.r.source, body).unwrap_or_else(|| format!("{outer}    "));
        let at = body.start + 1;
        let text = format!("\n{}\n{outer}}}\n\n{outer}{head}{{", wrapper.indented(&indent));
        self.r.edit(act, Span::empty(at), text);
    }

    /// The statement a scope's insertions go around: its own, or for a
    /// call, the innermost statement holding it.
    fn statement_of(&self, id: NodeId) -> Option<Span> {
        match self.r.graph.nodes[id].kind {
            Kind::JavaCall => self.r.enclosing_statement(id),
            _ => self.r.span(id),
        }
    }

    /// The initialiser's elements: within its braces or its call's
    /// parentheses.
    fn list(&self, id: NodeId) -> Option<List> {
        let found = self.r.single(id)?;
        let region = found.captures.get("ARGS").unwrap_or(&found.captures["VALUE"]).inside();
        Some(List { region, elements: list_elements(self.r.source, region) })
    }

    fn plan(&mut self, id: NodeId) -> Result<()> {
        let node = &self.r.graph.nodes[id];
        for (index, action) in node.actions.iter().enumerate() {
            let act = ActionId::new(id, index);
            match action {
                _ if action.is_shared() => {}
                Action::SetVisibility(visibility) => self.set_visibility(act, visibility),
                Action::AddModifiers(modifiers) => self.add_modifiers(act, modifiers),
                Action::DropModifiers(modifiers) => self.drop_modifiers(act, modifiers),
                Action::SetExtends(base) => self.set_extends(act, base),
                Action::AddImplements(interfaces) => self.add_implements(act, interfaces),
                Action::Prepend(code) if node.kind == Kind::JavaCase => {
                    self.prepend_case(act, code)
                }
                Action::Prepend(code) => self.insert_in_body(act, code, true),
                Action::InsertBefore(code) => self.r.insert_around(act, self.statement_of(id), code, false),
                Action::InsertAfter(code) => self.r.insert_around(act, self.statement_of(id), code, true),
                Action::ReplaceStatement(code) => {
                    if let Some(statement) = self.statement_of(id) {
                        self.r.replace_statement(act, statement, Some(code));
                    }
                }
                Action::Remove if node.kind == Kind::JavaAnnotation => {
                    self.remove_annotation_scope(act)
                }
                Action::Remove => {
                    if let Some(statement) = self.statement_of(id) {
                        self.r.replace_statement(act, statement, None);
                    }
                }
                Action::AddOr(clause) => self.extend_condition(act, "||", clause),
                Action::AddAnd(clause) => self.extend_condition(act, "&&", clause),
                Action::AddArgument(argument) => self.add_argument(act, argument),
                Action::ReplaceCallee(callee) => self.replace_callee(act, callee),
                Action::AppendElements(added) => {
                    if let Some(list) = self.list(id) {
                        self.r.append_elements(act, &list, added);
                    }
                }
                Action::RemoveElements(names) => {
                    if let Some(list) = self.list(id) {
                        self.r.remove_elements(act, &list, names);
                    }
                }
                Action::ReplaceElements(replaced) => {
                    if let Some(list) = self.list(id) {
                        self.r.replace_elements(act, &list, replaced);
                    }
                }
                Action::AddCases(blocks) => {
                    self.add_cases(act, blocks)?;
                }
                Action::AddLabels(labels) => self.add_labels(act, labels),
                Action::RenameToImpl { name, wrapper, visibility } => {
                    self.rename_to_impl(act, name, wrapper, visibility.as_deref())
                }
                Action::Append(blocks) => {
                    for code in blocks {
                        self.insert_in_body(act, code, false);
                    }
                }
                Action::SetValue(value) => self.set_value(act, value),
                Action::AddImports(names) => self.add_imports(act, names),
                Action::AddAnnotation(annotation) => self.add_annotation(act, annotation),
                Action::RemoveAnnotation(name) => self.remove_annotation(act, name),
                Action::ReplaceConstruction { with, .. } => {
                    self.replace_construction(act, with)
                }
                Action::AddEntries { entries, .. } if node.kind == Kind::JavaEnum => {
                    self.add_enum_constants(act, entries)
                }
                Action::AddEntries { entries, .. } => self.add_intdef_entries(act, entries),
                Action::RemoveImports(names) => self.remove_imports(act, names),
                // Resolved by `text`, once the scopes are bound.
                Action::Regex { .. } => {}
                _ => unreachable!("declare only builds valid Java actions"),
            }
        }
        Ok(())
    }
}

/// Records, on a resolution of `file`, what each Java node matched in `source`
/// and the edits its actions make.
pub fn resolve(ast_grep: &AstGrep, graph: &Graph, file: &str, source: &str) -> Result<Resolution> {
    let nodes: Vec<NodeId> = graph
        .file_nodes(file)
        .into_iter()
        .filter(|&id| !graph.nodes[id].kind.is_shared())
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
    let mut java = Java { ast_grep, r: Resolver::new(graph, source, &found) };
    for &id in &nodes {
        match graph.nodes[id].kind {
            Kind::JavaImports => java.r.bind_file(id),
            _ => java.bind(id),
        }
    }
    for &id in &nodes {
        java.plan(id)?;
    }
    Ok(java.r.resolution)
}

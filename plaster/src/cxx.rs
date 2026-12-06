// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The C++ vocabulary: the ast-grep rules each kind of scope matches with,
//! and how its actions become edits once matched. It records what it finds
//! on the graph's resolution; `Graph::check` decides whether that is valid.

use anyhow::Result;
use serde_json::{json, Value};

use crate::ast_grep::{AstGrep, Match, Matches, Rule};
use crate::code::{
    append_to_list, beside, collapse as collapse_list, element_removal, extended_condition,
    extended_expression, list_elements, parenthesised, removal, replacement, spaced,
};
use crate::decl::{Action, Kind};
use crate::edit::{indent_lines, line_indent};
use crate::graph::{Edit, Graph, NodeId, Resolution};
use crate::preprocessor;

/// Leading `[[attributes]]`, which `virtual` goes after.
/// An integer literal, not part of a name.
static INTEGER: std::sync::LazyLock<regex::Regex> =
    std::sync::LazyLock::new(|| regex::Regex::new(r"\b[0-9]+\b").expect("valid"));

static ATTRIBUTES: std::sync::LazyLock<regex::Regex> = std::sync::LazyLock::new(|| {
    regex::Regex::new(r"^(?:\[\[.*?\]\]\s*)*").expect("the pattern is valid")
});

/// Escapes `text` for an ast-grep (Rust `regex`) pattern.
fn escape_regex(text: &str) -> String {
    let mut escaped = String::with_capacity(text.len());
    for c in text.chars() {
        if "\\.+*?()|[]{}^$#&-~".contains(c) {
            escaped.push('\\');
        }
        escaped.push(c);
    }
    escaped
}

fn exact(text: &str) -> String {
    format!("^{}$", escape_regex(text))
}

/// The id of a node's rule, from its path: `type_Foo__method_Bar`.
fn rule_id(graph: &Graph, id: NodeId) -> String {
    // Identifier characters only, which ast-grep requires of a utility's
    // id; the node's number keeps names that read alike apart.
    let segments: Vec<String> = graph.nodes[id]
        .key
        .path
        .iter()
        .map(|(kind, name)| {
            let kind = kind.as_str().split_once('.').map_or("", |(_, k)| k);
            let name: String = name
                .chars()
                .map(|c| if c.is_ascii_alphanumeric() || c == '_' { c } else { '_' })
                .collect();
            format!("{kind}_{name}")
        })
        .collect();
    format!("{}__{id}", segments.join("__"))
}

/// The id of a node's rule as other rules refer to it: without its
/// captures, since ast-grep would unify them with the referring rule's.
fn scope_id(graph: &Graph, id: NodeId) -> String {
    format!("{}__scope", rule_id(graph, id))
}

/// `rule` with each capture made anonymous.
fn without_captures(rule: &Value) -> Value {
    match rule {
        Value::Object(fields) => Value::Object(
            fields
                .iter()
                .map(|(key, value)| match (key.as_str(), value.as_str()) {
                    ("pattern", Some(pattern)) if pattern.starts_with("$$$") => {
                        (key.clone(), json!("$$$"))
                    }
                    ("pattern", Some(pattern)) if pattern.starts_with('$') => {
                        (key.clone(), json!("$_"))
                    }
                    _ => (key.clone(), without_captures(value)),
                })
                .collect(),
        ),
        Value::Array(items) => Value::Array(items.iter().map(without_captures).collect()),
        other => other.clone(),
    }
}

fn access_id(graph: &Graph, type_id: NodeId) -> String {
    format!("{}__access_specifiers", rule_id(graph, type_id))
}

fn last_entry_id(graph: &Graph, enum_id: NodeId) -> String {
    format!("{}__last_entry", rule_id(graph, enum_id))
}

fn final_id(graph: &Graph, type_id: NodeId) -> String {
    format!("{}__final", rule_id(graph, type_id))
}

fn tokens_id(graph: &Graph, type_id: NodeId) -> String {
    format!("{}__name_tokens", rule_id(graph, type_id))
}

/// Binds a child matching `with` if there is one, and matches either way.
fn statement_kinds() -> Value {
    let kinds = [
        "expression_statement",
        "declaration",
        "return_statement",
        "if_statement",
        "for_statement",
        "for_range_loop",
        "while_statement",
        "do_statement",
        "switch_statement",
        "break_statement",
        "continue_statement",
        "throw_statement",
        "try_statement",
        "co_return_statement",
        "goto_statement",
        "labeled_statement",
    ];
    json!(kinds.iter().map(|k| json!({"kind": k})).collect::<Vec<_>>())
}

fn optional_capture(with: Value, without: Value) -> Value {
    json!({"any": [{"has": with}, {"not": {"has": without}}]})
}

/// Collapses runs of whitespace to single spaces, and trims.
fn collapse(text: &str) -> String {
    text.split_whitespace().collect::<Vec<_>>().join(" ")
}

/// Every code token spelling `name`: types, namespaces, identifiers, and
/// member initialisers naming a base.
pub fn name_tokens(name: &str) -> Value {
    json!({
        "regex": exact(name),
        "any": [
            {"kind": "type_identifier"},
            {"kind": "namespace_identifier"},
            {"kind": "identifier"},
            {"all": [
                {"kind": "field_identifier"},
                {"nthChild": 1},
                {"inside": {"kind": "field_initializer"}},
            ]},
        ],
    })
}

/// The types of a parameter list, `(const Foo& foo, int = 0)` or
/// `const Foo&, int`, as `const Foo&, int`: names and defaults dropped,
/// whitespace collapsed and none before `*` or `&`.
pub fn parameter_types(list: &str) -> String {
    static NAMED: std::sync::LazyLock<regex::Regex> = std::sync::LazyLock::new(|| {
        regex::Regex::new(r"^(.*?[\s*&>])[A-Za-z_]\w*$").expect("valid")
    });
    let list = list.trim();
    let list = list.strip_prefix('(').and_then(|l| l.strip_suffix(')')).unwrap_or(list);
    let mut parameters = Vec::new();
    let (mut depth, mut start) = (0i32, 0);
    for (i, c) in list.char_indices() {
        match c {
            '(' | '<' | '[' | '{' => depth += 1,
            ')' | '>' | ']' | '}' => depth -= 1,
            ',' if depth == 0 => {
                parameters.push(&list[start..i]);
                start = i + 1;
            }
            _ => {}
        }
    }
    parameters.push(&list[start..]);
    parameters
        .into_iter()
        .map(|p| {
            let p = collapse(p.split_once('=').map_or(p, |(p, _)| p));
            let p = p.replace(" *", "*").replace(" &", "&");
            // A name follows the type; a type alone, such as `int`, stays.
            match NAMED.captures(&p) {
                Some(named) if named[1].trim() != "const" => named[1].trim().to_owned(),
                _ => p,
            }
        })
        .filter(|p| !p.is_empty() && p != "void")
        .collect::<Vec<_>>()
        .join(", ")
}

/// The rules resolving `file`'s nodes needs, all run in one scan.
pub fn rules(graph: &Graph, file: &str) -> Vec<Rule> {
    let mut rules = Vec::new();
    for id in graph.file_nodes(file) {
        let node = &graph.nodes[id];
        // Matched by regex, or read from the text, in `resolve`, or by the
        // vocabulary every language shares.
        if matches!(
            node.kind,
            Kind::Regex
                | Kind::Feature
                | Kind::PpIf
                | Kind::MacroList
                | Kind::Metadata
                | Kind::Token
                | Kind::Anchor
                | Kind::TextFile
                | Kind::TextLine
                | Kind::TextRegion
                | Kind::ObjcInterface
                | Kind::ObjcImplementation
                | Kind::ObjcMethod
                | Kind::ObjcProperty
        ) {
            continue;
        }
        // Matched, with their own rules, as each header is placed.
        if node.kind == Kind::Includes {
            continue;
        }
        if node.kind == Kind::Enum {
            let id_rule = scope_id(graph, id);
            let mut all = vec![json!({"has": {"field": "body", "kind": "enumerator_list"}})];
            if !node.name.is_empty() {
                all.push(json!({"has": {"field": "name", "regex": exact(&node.name)}}));
            }
            // An anonymous enum, by one of its entries.
            if let Some(entry) = &node.qualifier {
                all.push(json!({"has": {"field": "body", "has": {
                    "kind": "enumerator",
                    "has": {"field": "name", "regex": exact(entry)},
                }}}));
            }
            let rule = json!({"kind": "enum_specifier", "all": all});
            rules.push(Rule::new(&rule_id(graph, id), rule.clone()));
            rules.push(Rule::new(&id_rule, rule));
            // Its last entry, which comments after it do not displace.
            rules.push(Rule::new(
                &last_entry_id(graph, id),
                json!({
                    "kind": "enumerator",
                    "nthChild": {"position": 1, "reverse": true, "ofRule": {"kind": "enumerator"}},
                    "inside": {"kind": "enumerator_list", "inside": {"matches": id_rule}},
                }),
            ));
            continue;
        }
        let parent = node.parent.map(|p| scope_id(graph, p));
        let rule = match node.kind {
            // A definition, not a declaration.
            kind @ (Kind::Type | Kind::Struct | Kind::Union) => json!({
                "any": match kind {
                    Kind::Struct => vec![json!({"kind": "struct_specifier"})],
                    Kind::Union => vec![json!({"kind": "union_specifier"})],
                    _ => vec![
                        json!({"kind": "class_specifier"}),
                        json!({"kind": "struct_specifier"}),
                        json!({"kind": "union_specifier"}),
                    ],
                },
                "all": [
                    {"has": {"field": "name", "regex": exact(&node.name)}},
                    {"has": {"field": "body", "kind": "field_declaration_list", "pattern": "$BODY"}},
                    optional_capture(
                        json!({"kind": "base_class_clause", "pattern": "$BASES"}),
                        json!({"kind": "base_class_clause"}),
                    ),
                ],
            }),
            Kind::Method | Kind::Constructor | Kind::Destructor => {
                let type_name = node.parent.map(|p| {
                    graph.nodes[p].name.rsplit("::").next().unwrap_or_default().to_owned()
                });
                let name = match node.kind {
                    Kind::Constructor => type_name.expect("constructors are in a type"),
                    Kind::Destructor => {
                        format!("~{}", type_name.expect("destructors are in a type"))
                    }
                    _ => node.name.clone(),
                };
                let all = vec![
                    json!({"any": [
                        {"kind": "field_declaration"},
                        {"kind": "declaration"},
                        {"all": [
                            {"kind": "function_definition"},
                            {"not": {"inside": {"kind": "template_declaration", "stopBy": "end"}}},
                        ]},
                    ]}),
                    json!({"has": {
                        "kind": "function_declarator",
                        "stopBy": "end",
                        "all": [
                            {"has": {"field": "declarator", "regex": exact(&name)}},
                            {"has": {"field": "parameters", "pattern": "$PARAMS"}},
                        ],
                    }}),
                    // A method's `const`, after its parameters.
                    optional_capture(
                        json!({"kind": "function_declarator", "stopBy": "end", "has": {"kind": "type_qualifier", "regex": "^const$", "pattern": "$CONST"}}),
                        json!({"kind": "function_declarator", "stopBy": "end", "has": {"kind": "type_qualifier", "regex": "^const$"}}),
                    ),
                ];
                json!({"all": all, "inside": {"matches": parent, "stopBy": "end"}})
            }
            // Directly in the type: its body's parent is the type.
            Kind::Section => json!({
                "kind": "access_specifier",
                "regex": exact(&node.name),
                "inside": {
                    "kind": "field_declaration_list",
                    "inside": {"matches": parent},
                },
            }),
            Kind::Name => name_tokens(&node.name),
            // The definition, named by its declarator as written there. The
            // optional captures give the function's return type.
            Kind::Function => json!({
                "kind": "function_definition",
                "all": [
                    {"has": {"field": "body", "pattern": "$BODY"}},
                    {"has": {
                        "kind": "function_declarator",
                        "stopBy": "end",
                        "all": [
                            {"has": {"field": "declarator", "pattern": "$FUNCTION", "regex": exact(&node.name)}},
                            {"has": {"field": "parameters", "pattern": "$PARAMS"}},
                            optional_capture(json!({"kind": "trailing_return_type", "has": {"kind": "type_descriptor", "pattern": "$TRAILING_RETURN_TYPE"}}),
                                json!({"kind": "trailing_return_type"})),
                        ],
                    }},
                    optional_capture(json!({"field": "type", "pattern": "$RETURN_TYPE"}),
                        json!({"field": "type", "pattern": "$_"})),
                    optional_capture(json!({"kind": "type_qualifier", "pattern": "$LEADING_QUALIFIER"}),
                        json!({"kind": "type_qualifier"})),
                ],
            }),
            Kind::Namespace => {
                let named = match node.name.as_str() {
                    "" => json!({"not": {"has": {"field": "name", "pattern": "$_"}}}),
                    name => json!({"has": {"field": "name", "regex": spaced(name)}}),
                };
                json!({
                    "kind": "namespace_definition",
                    "all": [named, {"has": {"field": "body", "pattern": "$BODY"}}],
                })
            }
            // By its start: the graph requires a single match.
            Kind::Statement => {
                let text = spaced(&node.name);
                json!({"any": statement_kinds(), "regex": &text[..text.len() - 1]})
            }
            Kind::Condition => json!({
                "kind": "if_statement",
                "all": [
                    {"has": {"field": "condition", "regex": parenthesised(&node.name), "pattern": "$CONDITION"}},
                    optional_capture(
                        json!({"field": "consequence", "kind": "compound_statement", "pattern": "$BODY"}),
                        json!({"field": "consequence", "kind": "compound_statement"}),
                    ),
                ],
            }),
            Kind::Call => {
                let mut all = vec![
                    json!({"has": {"field": "function", "regex": spaced(&node.name), "pattern": "$FUNCTION"}}),
                    json!({"has": {"field": "arguments", "pattern": "$ARGS"}}),
                ];
                if let Some(argument) = &node.qualifier {
                    all.push(
                        json!({"has": {"field": "arguments", "has": {"regex": spaced(argument)}}}),
                    );
                }
                json!({"kind": "call_expression", "all": all})
            }
            // The type constructed: a factory's first template argument, or
            // what `new` constructs.
            Kind::Construction => json!({
                "regex": spaced(&node.name),
                "any": [
                    {
                        "kind": "type_descriptor",
                        "nthChild": {"position": 1, "ofRule": {"kind": "type_descriptor"}},
                        "inside": {
                            "kind": "template_argument_list",
                            "inside": {
                                "kind": "template_function",
                                "has": {"field": "name", "regex": "^(make_unique|make_shared|MakeRefCounted|WrapUnique|MakeUnique)$"},
                            },
                        },
                    },
                    {
                        "any": [{"kind": "type_identifier"}, {"kind": "qualified_identifier"}, {"kind": "template_type"}],
                        "inside": {"kind": "new_expression", "field": "type"},
                    },
                ],
            }),
            Kind::Switch => json!({
                "kind": "switch_statement",
                "all": [
                    {"has": {"field": "condition", "regex": parenthesised(&node.name)}},
                    {"has": {"field": "body", "pattern": "$BODY"}},
                ],
            }),
            Kind::Case => {
                let label = match node.name.as_str() {
                    "default" => json!({"not": {"has": {"field": "value", "pattern": "$_"}}}),
                    label => {
                        json!({"has": {"field": "value", "regex": spaced(label), "pattern": "$VALUE"}})
                    }
                };
                let switch = scope_id(graph, node.parent.expect("cases are in a switch"));
                json!({
                    "kind": "case_statement",
                    "all": [label],
                    "inside": {"kind": "compound_statement", "inside": {"matches": switch}},
                })
            }
            Kind::Initialiser => json!({
                "kind": "init_declarator",
                "all": [
                    {"has": {"field": "declarator", "any": [
                        {"regex": exact(&node.name)},
                        {"has": {"kind": "identifier", "regex": exact(&node.name), "stopBy": "end"}},
                    ]}},
                    {"has": {
                        "field": "value",
                        "pattern": "$VALUE",
                        "any": [{"kind": "initializer_list"}, {"kind": "call_expression"}],
                        "all": [optional_capture(
                            json!({"field": "arguments", "pattern": "$ARGS"}),
                            json!({"field": "arguments", "pattern": "$_"}),
                        )],
                    }},
                ],
            }),
            Kind::Closure => {
                let mut declarator = json!({
                    "kind": "init_declarator",
                    "has": {"field": "declarator", "regex": exact(&node.name)},
                });
                if let Some(parent) = &parent {
                    declarator["inside"] = json!({"matches": parent, "stopBy": "end"});
                }
                json!({
                    "kind": "lambda_expression",
                    "all": [{"has": {"field": "captures", "pattern": "$CAPTURES"}}],
                    "inside": declarator,
                })
            }
            Kind::Field => json!({
                "kind": "field_declaration",
                "all": [
                    {"has": {"field": "declarator", "pattern": "$DECLARATOR", "any": [
                        {"regex": exact(&node.name)},
                        {"has": {"kind": "field_identifier", "regex": exact(&node.name), "stopBy": "end"}},
                    ]}},
                    optional_capture(
                        json!({"field": "default_value", "pattern": "$DEFAULT"}),
                        json!({"field": "default_value", "pattern": "$_"}),
                    ),
                    optional_capture(
                        json!({"kind": "type_qualifier", "regex": "^const$", "pattern": "$CONST"}),
                        json!({"kind": "type_qualifier", "regex": "^const$"}),
                    ),
                ],
                "inside": {"kind": "field_declaration_list", "inside": {"matches": parent}},
            }),
            Kind::Else => json!({
                "kind": "else_clause",
                "inside": {
                    "kind": "if_statement",
                    "has": {"field": "condition", "regex": parenthesised(&node.name)},
                },
                "all": [optional_capture(
                    json!({"kind": "compound_statement", "pattern": "$BODY"}),
                    json!({"kind": "compound_statement"}),
                )],
            }),
            Kind::Loop => {
                let header = spaced(&node.name);
                json!({
                    "any": [{"kind": "for_statement"}, {"kind": "for_range_loop"}, {"kind": "while_statement"}],
                    "regex": format!(r"^(?:for|while)\s*\(\s*{}\s*\)", &header[1..header.len() - 1]),
                    "all": [optional_capture(
                        json!({"field": "body", "kind": "compound_statement", "pattern": "$BODY"}),
                        json!({"field": "body", "kind": "compound_statement"}),
                    )],
                })
            }
            Kind::StaticAssert => {
                let text = spaced(&node.name);
                json!({
                    "kind": "static_assert_declaration",
                    "regex": &text[1..text.len() - 1],
                    "all": [{"has": {"field": "condition", "pattern": "$CONDITION"}}],
                })
            }
            Kind::Regex
            | Kind::Feature
            | Kind::Includes
            | Kind::Enum
            | Kind::PpIf
            | Kind::MacroList
            | Kind::Metadata => {
                unreachable!("skipped above")
            }
            Kind::GnTarget
            | Kind::GnTemplate
            | Kind::GnCondition
            | Kind::GnImports
            | Kind::GnVariable
            | Kind::PyOverride
            | Kind::TsImports
            | Kind::TsCall
            | Kind::TsType
            | Kind::TsMethod
            | Kind::TsProperties
            | Kind::TsInterface
            | Kind::TsEnum
            | Kind::TsVariable
            | Kind::TsFunction
            | Kind::TsObjectKey
            | Kind::TsStatement
            | Kind::PyImports
            | Kind::PyType
            | Kind::PyFunction
            | Kind::PyMethod
            | Kind::PyAssignment
            | Kind::PyCall
            | Kind::PyDictKey
            | Kind::PyEntry
            | Kind::PyCondition
            | Kind::PyMainGuard
            | Kind::PyStatement
            | Kind::Json5Entry
            | Kind::Json5List
            | Kind::JavaImports
            | Kind::JavaType
            | Kind::JavaMethod
            | Kind::JavaConstructor
            | Kind::JavaField
            | Kind::JavaEnum
            | Kind::JavaIntDef
            | Kind::JavaAnonymous
            | Kind::JavaConstruction
            | Kind::JavaCall
            | Kind::JavaStatement
            | Kind::JavaCondition
            | Kind::JavaInitialiser
            | Kind::JavaSwitch
            | Kind::JavaCase
            | Kind::JavaStaticBlock
            | Kind::JavaAnnotation => {
                unreachable!("`Graph::build` keeps other languages' scopes out of C++ files")
            }
            Kind::Token
            | Kind::Anchor
            | Kind::TextFile
            | Kind::TextLine
            | Kind::TextRegion
            | Kind::ObjcInterface
            | Kind::ObjcImplementation
            | Kind::ObjcMethod
            | Kind::ObjcProperty => unreachable!("skipped above"),
        };
        // Within its parent: types and functions in a namespace, and code
        // anywhere within its scope. Sections, cases, fields and closures
        // say where they are themselves.
        let mut rule = rule;
        let placed = matches!(
            node.kind,
            Kind::Method | Kind::Section | Kind::Case | Kind::Closure | Kind::Field
        );
        if let Some(parent) = &parent
            && !placed
        {
            rule["inside"] = json!({"matches": parent, "stopBy": "end"});
        }
        rules.push(Rule::new(&scope_id(graph, id), without_captures(&rule)));
        rules.push(Rule::new(&rule_id(graph, id), rule));
        match node.kind {
            Kind::Call => rules.push(Rule::new(
                &format!("{}__statement", rule_id(graph, id)),
                json!({"any": statement_kinds(), "has": {"matches": scope_id(graph, id), "stopBy": "end"}}),
            )),
            Kind::Switch => rules.push(Rule::new(
                &format!("{}__cases", rule_id(graph, id)),
                json!({
                    "kind": "case_statement",
                    "all": [optional_capture(
                        json!({"field": "value", "pattern": "$VALUE"}),
                        json!({"field": "value", "pattern": "$_"}),
                    )],
                    "inside": {"kind": "compound_statement", "inside": {"matches": scope_id(graph, id)}},
                }),
            )),
            _ => {}
        }
        if node.kind.is_type()
            && node.children.iter().any(|&c| {
                graph.nodes[c].kind == Kind::Section
                    && graph.nodes[c].actions.iter().any(|a| matches!(a, Action::Append(_)))
            })
        {
            // Every access specifier directly in the type, so a section's
            // end is where the next one starts.
            let id_rule = scope_id(graph, id);
            rules.push(Rule::new(
                &access_id(graph, id),
                json!({
                    "kind": "access_specifier",
                    "inside": {
                        "kind": "field_declaration_list",
                        "inside": {"matches": id_rule},
                    },
                }),
            ));
        }
        if node.kind.is_type() && node.actions.contains(&Action::DropFinal) {
            // The class head's `final`, not a method's.
            let type_rule = scope_id(graph, id);
            rules.push(Rule::new(
                &final_id(graph, id),
                json!({
                    "kind": "virtual_specifier",
                    "regex": "^final$",
                    "inside": {"matches": type_rule},
                }),
            ));
        }
        if node.kind.is_type() && node.actions.iter().any(|a| matches!(a, Action::Rename(_))) {
            // File-wide, so out-of-line definitions and uses outside the
            // class follow.
            rules.push(Rule::new(&tokens_id(graph, id), name_tokens(&node.name)));
        }
    }
    rules
}

struct Resolver<'a> {
    ast_grep: &'a AstGrep,
    language: &'a str,
    graph: &'a Graph,
    source: &'a str,
    matches: &'a Matches,
    resolution: Resolution,
    /// The node and action being planned, which own the edits made.
    current: (NodeId, usize),
}

impl Resolver<'_> {
    fn matches_of(&self, rule: &str) -> &[Match] {
        self.matches.get(rule).map(Vec::as_slice).unwrap_or(&[])
    }

    /// The node's single binding, with its captures, if it has exactly one.
    fn single(&self, id: NodeId) -> Option<&Match> {
        let [range] = self.resolution.bindings.get(&id)?.as_slice() else {
            return None;
        };
        self.matches_of(&rule_id(self.graph, id)).iter().find(|m| m.range == *range)
    }

    fn bind(&mut self, id: NodeId) {
        let node = &self.graph.nodes[id];
        // An overload, by its parameters' types.
        let signature = match node.kind {
            Kind::Method | Kind::Function => node.qualifier.clone(),
            _ => None,
        };
        let found: Vec<_> = self
            .matches_of(&rule_id(self.graph, id))
            .iter()
            .filter(|m| {
                signature.as_ref().is_none_or(|wanted| {
                    m.captures.get("PARAMS").is_some_and(|params| {
                        parameter_types(&self.source[params.clone()]) == *wanted
                    })
                })
            })
            .map(|m| m.range.clone())
            .collect();
        self.bind_ranges(id, found);
    }

    /// Binds `id` to those of `ranges` within its parent's.
    fn bind_ranges(&mut self, id: NodeId, ranges: Vec<std::ops::Range<usize>>) {
        let node = &self.graph.nodes[id];
        let whole_file = 0..self.source.len();
        let parents = match node.parent {
            Some(p) => self.resolution.bindings.get(&p).map_or(&[][..], Vec::as_slice),
            None => std::slice::from_ref(&whole_file),
        };
        let mut found: Vec<_> = ranges
            .into_iter()
            .filter(|r| parents.iter().any(|p| p.start <= r.start && r.end <= p.end))
            .collect();
        // A class may reopen a section; the first one is the section.
        if node.kind == Kind::Section {
            found.truncate(1);
        }
        if let Some(nth) = node.nth {
            found.sort_by_key(|r| r.start);
            found = found.into_iter().nth(nth as usize - 1).into_iter().collect();
        }
        self.resolution.bindings.insert(id, found);
    }

    fn edit(
        &mut self,
        range: std::ops::Range<usize>,
        text: String,
        within: Option<NodeId>,
        origin: &str,
    ) {
        let made_by = vec![self.current];
        self.resolution.edits.push(crate::graph::Edit {
            range,
            text,
            within,
            creates: None,
            made_by,
            origin: origin.to_owned(),
        });
    }

    /// The offset just past the `:` ending an access specifier.
    fn after_colon(&self, specifier: &Match) -> Option<usize> {
        self.source[specifier.range.end..].starts_with(':').then_some(specifier.range.end + 1)
    }

    fn plan(&mut self, id: NodeId) {
        let graph = self.graph;
        let node = &graph.nodes[id];
        for (index, action) in node.actions.iter().enumerate() {
            self.current = (id, index);
            if action.is_shared() {
                continue;
            }
            match (node.kind, action) {
                (kind, Action::Rename(rename)) if kind.is_type() => {
                    let tokens: Vec<_> = self
                        .matches_of(&tokens_id(graph, id))
                        .iter()
                        .map(|m| m.range.clone())
                        .collect();
                    for range in tokens {
                        self.edit(range, rename.clone(), None, &node.origin);
                    }
                }
                (kind, Action::Friend(_) | Action::FriendTest { .. }) if kind.is_type() => {
                    let Some(private) = graph.child(id, Kind::Section, "private") else {
                        continue;
                    };
                    let Some(at) = self.single(private).and_then(|m| self.after_colon(m)) else {
                        continue;
                    };
                    let line = match action {
                        Action::FriendTest { suite, name } => {
                            format!("FRIEND_TEST_ALL_PREFIXES({suite}, {name});")
                        }
                        Action::Friend(friend) => format!("friend {friend};"),
                        _ => unreachable!("matched above"),
                    };
                    let member = format!("{} ", line_indent(self.source, at));
                    let text = format!("\n{}", indent_lines(&line, &member));
                    self.edit(at..at, text, Some(id), &node.origin);
                }
                (kind, Action::ChangeBase(bases)) if kind.is_type() => {
                    let Some(found) = self.single(id).cloned() else {
                        continue;
                    };
                    let Some(clause) = found.captures.get("BASES").cloned() else {
                        self.resolution.conflicts.push((id, "has no base classes".to_owned()));
                        continue;
                    };
                    for (old, new) in bases {
                        let pattern = regex::Regex::new(&format!(
                            r"(?:^|[^\w:]){}(?:$|[^\w:])",
                            regex::escape(old)
                        ))
                        .expect("escaped");
                        let text = &self.source[clause.clone()];
                        match pattern.find(text) {
                            Some(m) => {
                                let offset = m.as_str().find(old.as_str()).expect("matched it");
                                let start = clause.start + m.start() + offset;
                                self.edit(
                                    start..start + old.len(),
                                    new.clone(),
                                    Some(id),
                                    &node.origin,
                                );
                            }
                            None => self
                                .resolution
                                .conflicts
                                .push((id, format!("does not derive from `{old}`"))),
                        }
                    }
                }
                (Kind::Method | Kind::Field, Action::DropConst) => {
                    let Some(found) = self.single(id).cloned() else {
                        continue;
                    };
                    let Some(qualifier) = found.captures.get("CONST").cloned() else {
                        self.resolution.conflicts.push((id, "is not const".to_owned()));
                        continue;
                    };
                    // A method's `const` with the blanks before it, a
                    // field's with those after it.
                    let range = match node.kind {
                        Kind::Method => {
                            let before = self.source[..qualifier.start].trim_end().len();
                            before..qualifier.end
                        }
                        _ => {
                            let rest = &self.source[qualifier.end..];
                            qualifier.start..qualifier.end + rest.len() - rest.trim_start().len()
                        }
                    };
                    self.edit(range, String::new(), Some(id), &node.origin);
                }
                (Kind::Call, Action::Wrap(format)) => {
                    let Some(call) = self.single(id).map(|m| m.range.clone()) else {
                        continue;
                    };
                    let text = format.replacen("{}", &self.source[call.clone()], 1);
                    self.edit(call, text, Some(id), &node.origin);
                }
                (Kind::Case, Action::Remove) => {
                    let Some(case) = self.single(id).map(|m| m.range.clone()) else {
                        continue;
                    };
                    let range = removal(self.source, &case);
                    self.edit(range, String::new(), None, &node.origin);
                }
                (Kind::Function, Action::RenameToImpl { name, wrapper, .. }) => {
                    let Some(found) = self.single(id).cloned() else {
                        continue;
                    };
                    let body = found.captures["BODY"].clone();
                    let function = found.captures["FUNCTION"].clone();
                    let declarator = &self.source[function.clone()];
                    let last = function.start + declarator.rfind("::").map_or(0, |i| i + 2);
                    let mut head = self.source[found.range.start..body.start].to_owned();
                    head.replace_range(
                        last - found.range.start..function.end - found.range.start,
                        name,
                    );
                    let outer = line_indent(self.source, found.range.start).to_owned();
                    let indent =
                        self.first_statement_indent(&body).unwrap_or_else(|| format!("{outer}  "));
                    let at = body.start + 1;
                    let text = format!(
                        "\n{}\n{outer}}}\n\n{outer}{head}{{",
                        indent_lines(wrapper, &indent)
                    );
                    self.edit(at..at, text, Some(id), &node.origin);
                }
                (Kind::Method | Kind::Destructor, Action::MakeVirtual { .. }) => {
                    // At the start of each overload's declaration, after any
                    // attributes; the graph checks their number.
                    let ranges = self.resolution.bindings.get(&id).cloned().unwrap_or_default();
                    for range in ranges {
                        let at = range.start
                            + ATTRIBUTES.find(&self.source[range.start..]).map_or(0, |m| m.end());
                        self.edit(at..at, "virtual ".to_owned(), Some(id), &node.origin);
                    }
                }
                (Kind::Name, Action::Rename(rename)) => {
                    let tokens = self.resolution.bindings.get(&id).cloned().unwrap_or_default();
                    for range in tokens {
                        self.edit(range, rename.clone(), None, &node.origin);
                    }
                }
                (Kind::Feature, Action::SetDefault { value, .. }) => {
                    // In every definition, one per `#if` branch.
                    let ranges = self.resolution.bindings.get(&id).cloned().unwrap_or_default();
                    for range in ranges {
                        let captures = feature_pattern(&node.name)
                            .captures(&self.source[range.clone()])
                            .expect("the binding is a match");
                        let group = |i| captures.get(i).map_or("", |m| m.as_str());
                        // The arguments before the default, and their layout,
                        // are kept; only the default and the macro change.
                        let text = format!(
                            "{}BASE_OVERRIDDEN_FEATURE({}{}{}{value}{}",
                            group(1),
                            group(2),
                            group(3),
                            group(4),
                            group(5)
                        );
                        self.edit(range, text, Some(id), &node.origin);
                    }
                }
                (kind, Action::DropFinal) if kind.is_type() => {
                    let Some(type_range) = self.single(id).map(|m| m.range.clone()) else {
                        continue;
                    };
                    let found = self
                        .matches_of(&final_id(graph, id))
                        .iter()
                        .map(|m| m.range.clone())
                        .find(|r| type_range.start <= r.start && r.end <= type_range.end);
                    let Some(specifier) = found else {
                        self.resolution.conflicts.push((id, "the class is not final".to_owned()));
                        continue;
                    };
                    // The space before `final` goes with it.
                    let start = if self.source[..specifier.start].ends_with(' ') {
                        specifier.start - 1
                    } else {
                        specifier.start
                    };
                    self.edit(start..specifier.end, String::new(), Some(id), &node.origin);
                }
                (Kind::Includes, Action::AddIncludes(headers)) => {
                    match crate::include::add(
                        self.ast_grep,
                        self.language,
                        self.source,
                        headers,
                        self.current,
                    ) {
                        Ok(added) => {
                            for header in &added.already {
                                self.resolution
                                    .conflicts
                                    .push((id, format!("{header} is already included")));
                            }
                            for header in &added.nowhere {
                                self.resolution.conflicts.push((
                                    id,
                                    format!("there is nowhere to include {header}: the file opens with code"),
                                ));
                            }
                            for insertion in added.insertions.into_insertions() {
                                let at = insertion.at;
                                self.edit(at..at, insertion.text, None, &node.origin);
                            }
                        }
                        Err(error) => self.resolution.conflicts.push((id, format!("{error:#}"))),
                    }
                }
                (Kind::Function, Action::Then { code, result_var, return_type }) => {
                    let Some(found) = self.single(id).cloned() else {
                        continue;
                    };
                    let (Some(body), Some(function)) =
                        (found.captures.get("BODY"), found.captures.get("FUNCTION"))
                    else {
                        continue;
                    };
                    // What the lambda returns: the trailing return type, or
                    // the type (and a leading qualifier) up to the name.
                    let span = |name: &str| {
                        found
                            .captures
                            .get(name)
                            .map(|r| collapse(&self.source[r.start..function.start]))
                    };
                    let return_type = return_type
                        .clone()
                        .or_else(|| {
                            found
                                .captures
                                .get("TRAILING_RETURN_TYPE")
                                .map(|r| collapse(&self.source[r.clone()]))
                        })
                        .or_else(|| span("LEADING_QUALIFIER"))
                        .or_else(|| span("RETURN_TYPE"))
                        .unwrap_or_else(|| "void".to_owned());
                    let declaration = result_var
                        .as_ref()
                        .map(|var| format!("{return_type} {var} = "))
                        .unwrap_or_default();
                    let indent = format!("{}  ", line_indent(self.source, found.range.start));
                    // The upstream body is wrapped as it is, not reindented:
                    // the lambda opens after its `{`, and closes, followed by
                    // the code, on the line of its `}`.
                    let head = body.start + 1;
                    self.edit(
                        head..head,
                        format!("\n{indent}{declaration}[&]() -> {return_type} {{"),
                        Some(id),
                        &node.origin,
                    );
                    let tail = self.line_start(body.end - 1);
                    let text = format!("{indent}}}();\n{}\n", indent_lines(code, &indent));
                    self.edit(tail..tail, text, Some(id), &node.origin);
                }
                (Kind::Function, Action::Before(code)) => {
                    let Some(found) = self.single(id).cloned() else {
                        continue;
                    };
                    let Some(body) = found.captures.get("BODY") else {
                        continue;
                    };
                    // One level in from the definition, outside the lambda.
                    let indent = format!("{}  ", line_indent(self.source, found.range.start));
                    let at = body.start + 1;
                    self.edit(
                        at..at,
                        format!("\n{}", indent_lines(code, &indent)),
                        Some(id),
                        &node.origin,
                    );
                }
                (Kind::Includes, Action::AfterIncludes(code)) => {
                    match crate::include::after(self.ast_grep, self.language, self.source, code) {
                        Ok(Some((at, text))) => self.edit(at..at, text, None, &node.origin),
                        Ok(None) => self.resolution.conflicts.push((
                            id,
                            "the file opens with no directive to insert after".to_owned(),
                        )),
                        Err(error) => self.resolution.conflicts.push((id, format!("{error:#}"))),
                    }
                }
                (Kind::Enum, Action::AddEntries { entries, last }) => {
                    self.add_entries(id, entries, last.as_deref())
                }
                (Kind::Section, Action::Prepend(code)) => self.prepend_member(id, code),
                (Kind::Section, Action::Append(blocks)) => self.append_member(id, blocks),
                (Kind::Function, Action::Prepend(code)) => {
                    let Some(found) = self.single(id) else {
                        continue;
                    };
                    let Some(body) = found.captures.get("BODY") else {
                        continue;
                    };
                    // After the body's `{`, aligned with its first statement,
                    // or one level in from the definition if it has none.
                    let at = body.start + 1;
                    let inner = &self.source[at..body.end.saturating_sub(1)];
                    // Preprocessor lines, and comments ahead of them, may sit
                    // at column 0, so they do not count.
                    let statement = inner.lines().skip(1).find(|l| {
                        let line = l.trim_start();
                        !line.is_empty() && !line.starts_with('#') && !line.starts_with("//")
                    });
                    let indent = match statement {
                        Some(line) => line[..line.len() - line.trim_start().len()].to_owned(),
                        None => format!("{}  ", line_indent(self.source, found.range.start)),
                    };
                    let text = format!("\n{}", indent_lines(code, &indent));
                    self.edit(at..at, text, Some(id), &node.origin);
                }
                // Resolved by `text`, once the scopes are bound.
                (Kind::Regex, Action::Regex { .. }) => {}
                (_, Action::InsertBefore(code)) => self.insert_around(id, code, false),
                (_, Action::InsertAfter(code)) => self.insert_around(id, code, true),
                (Kind::Statement, Action::ReplaceStatement(code)) => {
                    let Some(statement) = self.single(id).map(|m| m.range.clone()) else {
                        continue;
                    };
                    let text = replacement(self.source, code, &statement);
                    self.edit(statement, text, Some(id), &node.origin);
                }
                (Kind::Statement, Action::Remove) => {
                    let Some(statement) = self.single(id).map(|m| m.range.clone()) else {
                        continue;
                    };
                    // Its lines, beside the statement, so not within it.
                    let range = removal(self.source, &statement);
                    self.edit(range, String::new(), None, &node.origin);
                }
                (Kind::Condition, Action::AddOr(clause)) => self.extend_condition(id, "||", clause),
                (Kind::Condition, Action::AddAnd(clause)) => {
                    self.extend_condition(id, "&&", clause)
                }
                (Kind::Condition | Kind::Else | Kind::Loop, Action::Prepend(code)) => {
                    let Some(found) = self.single(id).cloned() else {
                        continue;
                    };
                    let Some(body) = found.captures.get("BODY").cloned() else {
                        self.resolution
                            .conflicts
                            .push((id, "has no braces to prepend to".to_owned()));
                        continue;
                    };
                    let indent = self.first_statement_indent(&body).unwrap_or_else(|| {
                        format!("{}  ", line_indent(self.source, found.range.start))
                    });
                    let at = body.start + 1;
                    self.edit(
                        at..at,
                        format!("\n{}", indent_lines(code, &indent)),
                        Some(id),
                        &node.origin,
                    );
                }
                (Kind::Call, Action::AddArgument(argument)) => {
                    let Some(args) = self.single(id).map(|m| m.captures["ARGS"].clone()) else {
                        continue;
                    };
                    let close = args.end - 1;
                    let (range, text) = if self.source[args.start + 1..close].trim().is_empty() {
                        (args.start + 1..close, argument.clone())
                    } else {
                        (close..close, format!(", {argument}"))
                    };
                    self.edit(range, text, Some(id), &node.origin);
                }
                (Kind::Call, Action::ReplaceCallee(callee)) => {
                    let Some(function) = self.single(id).map(|m| m.captures["FUNCTION"].clone())
                    else {
                        continue;
                    };
                    self.edit(function, callee.clone(), Some(id), &node.origin);
                }
                (Kind::Construction, Action::ReplaceConstruction { with, factory, .. }) => {
                    let sites = self.resolution.bindings.get(&id).cloned().unwrap_or_default();
                    for site in sites {
                        let range = match factory {
                            false => Some(site),
                            true => self.factory_call(&site),
                        };
                        match range {
                            Some(range) => self.edit(range, with.clone(), None, &node.origin),
                            None => self.resolution.conflicts.push((
                                id,
                                "constructs with `new`, which no factory call replaces".to_owned(),
                            )),
                        }
                    }
                }
                (Kind::Switch, Action::AddCases(blocks)) => {
                    if let Err(error) = self.add_cases(id, blocks) {
                        self.resolution.conflicts.push((id, format!("{error:#}")));
                    }
                }
                (Kind::Case, Action::AddLabels(labels)) => {
                    let Some(at) = self.after_case_colon(id) else {
                        continue;
                    };
                    let indent =
                        line_indent(self.source, self.single(id).expect("bound").range.start)
                            .to_owned();
                    let text: String =
                        labels.iter().map(|l| format!("\n{indent}case {l}:")).collect();
                    self.edit(at..at, text, Some(id), &node.origin);
                }
                (Kind::Case, Action::Prepend(code)) => {
                    let Some(at) = self.after_case_colon(id) else {
                        continue;
                    };
                    let start = self.single(id).expect("bound").range.start;
                    let next = self.source[at..].lines().nth(1).unwrap_or_default();
                    let trimmed = next.trim_start();
                    let indent = if trimmed.is_empty()
                        || trimmed.starts_with("case ")
                        || trimmed.starts_with("default")
                    {
                        format!("{}  ", line_indent(self.source, start))
                    } else {
                        next[..next.len() - trimmed.len()].to_owned()
                    };
                    self.edit(
                        at..at,
                        format!("\n{}", indent_lines(code, &indent)),
                        Some(id),
                        &node.origin,
                    );
                }
                (Kind::Initialiser, Action::AppendElements(added)) => {
                    self.append_elements(id, added)
                }
                (Kind::Initialiser, Action::RemoveElements(names)) => {
                    self.remove_elements(id, names)
                }
                (Kind::Initialiser, Action::ReplaceElements(replaced)) => {
                    self.replace_elements(id, replaced)
                }
                (Kind::Closure, Action::AddCapture(captures)) => {
                    let Some(list) = self.single(id).map(|m| m.captures["CAPTURES"].clone()) else {
                        continue;
                    };
                    let close = list.end - 1;
                    let joined = captures.join(", ");
                    let (range, text) = if self.source[list.start + 1..close].trim().is_empty() {
                        (list.start + 1..close, joined)
                    } else {
                        (close..close, format!(", {joined}"))
                    };
                    self.edit(range, text, Some(id), &node.origin);
                }
                (Kind::Field, Action::SetValue(value)) => {
                    let Some(found) = self.single(id).cloned() else {
                        continue;
                    };
                    match found.captures.get("DEFAULT") {
                        Some(default) => {
                            self.edit(default.clone(), value.clone(), Some(id), &node.origin)
                        }
                        None => {
                            let end = found.captures["DECLARATOR"].end;
                            self.edit(end..end, format!(" = {value}"), Some(id), &node.origin);
                        }
                    }
                }
                (Kind::PpIf, Action::SetCondition { value, .. }) => {
                    let ranges = self.resolution.bindings.get(&id).cloned().unwrap_or_default();
                    let branches = preprocessor::branches(self.source);
                    for range in ranges {
                        let condition = self.directive_argument(range.start);
                        self.edit(condition, value.clone(), Some(id), &node.origin);
                        // The `#else` and `#endif` comments naming it follow
                        // it, beside the branch.
                        let branch = branches
                            .iter()
                            .find(|b| b.range.start == range.start)
                            .expect("bound to it");
                        for closing in &branch.closing {
                            if let Some(named) =
                                preprocessor::comment_naming(self.source, closing, &node.name)
                            {
                                self.edit(named, value.clone(), None, &node.origin);
                            }
                        }
                    }
                }
                (Kind::PpIf, Action::AddOr(clause) | Action::AddAnd(clause)) => {
                    let Some(range) =
                        self.single(id).map(|m| m.range.clone()).or_else(|| self.only(id))
                    else {
                        continue;
                    };
                    let joint = if matches!(action, Action::AddOr(_)) { "||" } else { "&&" };
                    let condition = self.directive_argument(range.start);
                    let (range, text) = extended_expression(self.source, &condition, joint, clause);
                    self.edit(range, text, Some(id), &node.origin);
                }
                (
                    Kind::MacroList,
                    Action::PrependElements(entries) | Action::AppendElements(entries),
                ) => {
                    let Some(range) = self.only(id) else {
                        continue;
                    };
                    let Some(list) = preprocessor::macro_lists(self.source, &node.name)
                        .into_iter()
                        .find(|l| l.range == range)
                    else {
                        continue;
                    };
                    let Some(first) = list.entries.first() else {
                        self.resolution.conflicts.push((id, "has no entries".to_owned()));
                        continue;
                    };
                    let indent = line_indent(self.source, first.start).to_owned();
                    if matches!(action, Action::PrependElements(_)) {
                        let at = first.start;
                        let text: String =
                            entries.iter().map(|e| format!("{indent}{e} \\\n")).collect();
                        self.edit(at..at, text, Some(id), &node.origin);
                    } else {
                        let last = list.entries.last().expect("not empty").end;
                        let lines: Vec<String> =
                            entries.iter().map(|e| format!("{indent}{e}")).collect();
                        self.edit(
                            last..last,
                            format!(" \\\n{}", lines.join(" \\\n")),
                            Some(id),
                            &node.origin,
                        );
                    }
                }
                (Kind::Metadata, Action::AppendElements(lines)) => {
                    let Some(range) = self.only(id) else {
                        continue;
                    };
                    let end = range.start
                        + self.source[range.clone()].rfind("END_METADATA").expect("found by it");
                    let at = self.line_start(end);
                    let text: String = lines.iter().map(|l| format!("{l}\n")).collect();
                    self.edit(at..at, text, Some(id), &node.origin);
                }
                (Kind::Metadata, Action::MoveToEnd) => {
                    let Some(range) = self.only(id) else {
                        continue;
                    };
                    // With the blank line after it, to the end, a blank line
                    // ahead of it.
                    let end = if self.source[range.end..].starts_with("\n\n") {
                        range.end + 2
                    } else {
                        range.end
                    };
                    self.edit(range.start..end, String::new(), None, &node.origin);
                    let at = self.source.len();
                    let lead = if self.source.ends_with('\n') { "\n" } else { "\n\n" };
                    let block = self.source[range.clone()].to_owned();
                    self.edit(at..at, format!("{lead}{block}\n"), None, &node.origin);
                }
                (Kind::Function, Action::MoveOut) => {
                    let Some(function) = self.only(id) else {
                        continue;
                    };
                    let namespace = node
                        .parent
                        .filter(|&p| self.graph.nodes[p].kind == Kind::Namespace)
                        .and_then(|p| self.only(p));
                    let Some(namespace) = namespace else {
                        self.resolution
                            .conflicts
                            .push((id, "is not in a namespace to move out of".to_owned()));
                        continue;
                    };
                    // The function with the comment lines directly above it.
                    let mut start = self.line_start(function.start);
                    while start > 0 {
                        let above = self.line_start(start - 1);
                        if !self.source[above..start - 1].trim_start().starts_with("//") {
                            break;
                        }
                        start = above;
                    }
                    let end = self.source[function.end..]
                        .find('\n')
                        .map_or(self.source.len(), |e| function.end + e + 1);
                    // One of the blank lines around it goes with it.
                    let blank_before = start >= 2 && &self.source[start - 2..start] == "\n\n";
                    let cut = match blank_before && self.source[end..].starts_with('\n') {
                        true => start..end + 1,
                        false => start..end,
                    };
                    // After the namespace's closing line, with what edits it.
                    let close = self.source[namespace.end..]
                        .find('\n')
                        .map_or(self.source.len(), |e| namespace.end + e + 1);
                    self.resolution.moves.push(crate::graph::Move {
                        range: start..end,
                        cut,
                        to: close,
                        lead: "\n".to_owned(),
                        made_by: self.current,
                        origin: node.origin.clone(),
                    });
                }
                (Kind::StaticAssert, Action::Adjust(by)) => {
                    let Some(condition) = self.single(id).map(|m| m.captures["CONDITION"].clone())
                    else {
                        continue;
                    };
                    let text = &self.source[condition.clone()];
                    let Some(number) = INTEGER.find(text) else {
                        self.resolution
                            .conflicts
                            .push((id, "compares no integer to adjust".to_owned()));
                        continue;
                    };
                    let range = condition.start + number.start()..condition.start + number.end();
                    let adjusted = match by {
                        by if *by < 0 => format!("{} - {}", number.as_str(), -by),
                        by => format!("{} + {by}", number.as_str()),
                    };
                    self.edit(range, adjusted, Some(id), &node.origin);
                }
                _ => unreachable!("declare only builds valid actions"),
            }
        }
    }

    fn add_entries(&mut self, id: NodeId, entries: &[String], last: Option<&str>) {
        let graph = self.graph;
        let node = &graph.nodes[id];
        let Some(enum_range) = self.single(id).map(|m| m.range.clone()) else {
            return;
        };
        let Some(entry) = self
            .matches_of(&last_entry_id(graph, id))
            .iter()
            .map(|m| m.range.clone())
            .find(|r| enum_range.start <= r.start && r.end <= enum_range.end)
        else {
            self.resolution.conflicts.push((id, "the enum has no entries".to_owned()));
            return;
        };
        let text = &self.source[entry.clone()];
        let name: String = text.chars().take_while(|c| c.is_alphanumeric() || *c == '_').collect();
        let indent = line_indent(self.source, entry.start).to_owned();
        let block = entries.join(&format!(",\n{indent}")) + ",";
        match last {
            Some(sentinel) => {
                if name != sentinel {
                    self.resolution
                        .conflicts
                        .push((id, format!("the enum ends in `{name}`, not in `{sentinel}`")));
                    return;
                }
                // The sentinel stays last; one carrying a value follows the
                // last new entry.
                let value = if text.contains('=') {
                    let new_last: String = entries[entries.len() - 1]
                        .chars()
                        .take_while(|c| c.is_alphanumeric() || *c == '_')
                        .collect();
                    format!(" = {new_last}")
                } else {
                    String::new()
                };
                let replacement = format!("{block}\n{indent}{name}{value}");
                self.edit(entry, replacement, Some(id), &node.origin);
            }
            None => {
                // After the last entry and its comma, if it has one.
                let rest = &self.source[entry.end..];
                let comma = rest.len() - rest.trim_start_matches([' ', '\t']).len();
                let (at, lead) = if rest[comma..].starts_with(',') {
                    (entry.end + comma + 1, "")
                } else {
                    (entry.end, ",")
                };
                self.edit(at..at, format!("{lead}\n{indent}{block}"), Some(id), &node.origin);
            }
        }
    }

    fn prepend_member(&mut self, section: NodeId, code: &str) {
        let graph = self.graph;
        let node = &graph.nodes[section];
        let type_id = node.parent.expect("sections have a type");
        if let Some(at) = self.single(section).and_then(|m| self.after_colon(m)) {
            // At the head of the existing section.
            let member = format!("{} ", line_indent(self.source, at));
            let text = format!("\n{}", indent_lines(code, &member));
            self.edit(at..at, text, Some(type_id), &node.origin);
            return;
        }
        self.create_section(section, code);
    }

    /// The offset where the line holding `offset` starts.
    fn line_start(&self, offset: usize) -> usize {
        self.source[..offset].rfind('\n').map_or(0, |i| i + 1)
    }

    /// The whole of `std::make_unique<T>` whose `T` is `site`: from the
    /// factory's name to its `>`.
    fn factory_call(&self, site: &std::ops::Range<usize>) -> Option<std::ops::Range<usize>> {
        let head = self.source[..site.start].trim_end();
        let open = head.strip_suffix('<')?.len();
        let name = self.source[..open].trim_end();
        let start = name
            .rfind(|c: char| !(c.is_ascii_alphanumeric() || c == '_' || c == ':'))
            .map_or(0, |i| i + 1);
        let rest = &self.source[site.end..];
        let close = site.end + rest.len() - rest.trim_start().len();
        self.source[close..].starts_with('>').then_some(start..close + 1)
    }

    /// The node's single binding, for a scope read from the text.
    fn only(&self, id: NodeId) -> Option<std::ops::Range<usize>> {
        match self.resolution.bindings.get(&id)?.as_slice() {
            [range] => Some(range.clone()),
            _ => None,
        }
    }

    /// The condition of the directive starting at `start`.
    fn directive_argument(&self, start: usize) -> std::ops::Range<usize> {
        preprocessor::directives(self.source)
            .into_iter()
            .find(|d| d.range.start == start)
            .map(|d| d.argument)
            .expect("bound to a directive")
    }

    /// The statement a scope's insertions go around: its own, or for a
    /// call, the innermost statement holding it.
    fn statement_of(&self, id: NodeId) -> Option<std::ops::Range<usize>> {
        let found = self.single(id)?.range.clone();
        if self.graph.nodes[id].kind != Kind::Call {
            return Some(found);
        }
        self.matches_of(&format!("{}__statement", rule_id(self.graph, id)))
            .iter()
            .map(|m| m.range.clone())
            .filter(|r| r.start <= found.start && found.end <= r.end)
            .min_by_key(|r| r.end - r.start)
    }

    /// Statements beside the scope's statement, so not within the scope.
    fn insert_around(&mut self, id: NodeId, code: &str, after: bool) {
        let origin = self.graph.nodes[id].origin.clone();
        let Some(statement) = self.statement_of(id) else {
            if self.single(id).is_some() {
                self.resolution.conflicts.push((id, "is not in a statement".to_owned()));
            }
            return;
        };
        let (range, text) = beside(self.source, &statement, code, after);
        self.edit(range, text, None, &origin);
    }

    fn extend_condition(&mut self, id: NodeId, joint: &str, clause: &str) {
        let Some(condition) = self.single(id).map(|m| m.captures["CONDITION"].clone()) else {
            return;
        };
        let origin = self.graph.nodes[id].origin.clone();
        let (range, text) = extended_condition(self.source, &condition, joint, clause);
        self.edit(range, text, Some(id), &origin);
    }

    /// The indent of the first line after a block's `{` holding code.
    fn first_statement_indent(&self, block: &std::ops::Range<usize>) -> Option<String> {
        self.source[block.start + 1..block.end.saturating_sub(1)]
            .lines()
            .skip(1)
            .find(|l| {
                let line = l.trim_start();
                !line.is_empty() && !line.starts_with('#') && !line.starts_with("//")
            })
            .map(|l| l[..l.len() - l.trim_start().len()].to_owned())
    }

    /// Just past the `:` ending a case's label.
    fn after_case_colon(&self, id: NodeId) -> Option<usize> {
        let found = self.single(id)?;
        let label_end = match found.captures.get("VALUE") {
            Some(value) => value.end,
            None => found.range.start + "default".len(),
        };
        let rest = &self.source[label_end..found.range.end];
        let blanks = rest.len() - rest.trim_start().len();
        rest[blanks..].starts_with(':').then_some(label_end + blanks + 1)
    }

    /// The cases, ahead of `default` or after the last, a label per line.
    /// Cases, as code, at the top of the switch.
    fn add_cases(&mut self, id: NodeId, blocks: &[String]) -> Result<()> {
        let Some(switch) = self.single(id).cloned() else {
            return Ok(());
        };
        let origin = self.graph.nodes[id].origin.clone();
        let groups: Vec<Match> = self
            .matches_of(&format!("{}__cases", rule_id(self.graph, id)))
            .iter()
            .filter(|m| switch.range.start <= m.range.start && m.range.end <= switch.range.end)
            .cloned()
            .collect();
        let Some(first) = groups.first() else {
            self.resolution.conflicts.push((id, "has no cases to add to".to_owned()));
            return Ok(());
        };
        let label_indent = line_indent(self.source, first.range.start).to_owned();
        let label = |g: &Match| match g.captures.get("VALUE") {
            Some(v) => collapse_list(&self.source[v.clone()]),
            None => "default".to_owned(),
        };
        let existing: Vec<String> = groups.iter().map(label).collect();
        let mut text = String::new();
        for block in blocks {
            let cases = match crate::cases::parse(self.ast_grep, self.language, block)? {
                Ok(cases) => cases,
                Err(problem) => {
                    self.resolution.conflicts.push((id, problem));
                    return Ok(());
                }
            };
            if let Some(present) = cases.labels.iter().find(|l| existing.contains(l)) {
                self.resolution.conflicts.push((id, format!("already has a case `{present}`")));
                return Ok(());
            }
            if cases.falls_through {
                self.resolution
                    .conflicts
                    .push((id, "`add_case` ends in labels without statements".to_owned()));
                return Ok(());
            }
            text.push_str(&format!("{}\n", indent_lines(block, &label_indent)));
        }
        // At the top, where no case falls into them.
        let at = self.line_start(first.range.start);
        self.edit(at..at, text, Some(id), &origin);
        Ok(())
    }

    /// Within the braced list the variable is initialised with, directly or
    /// as a call's single argument; or within the call's parentheses.
    fn initialiser_region(&self, found: &Match) -> std::ops::Range<usize> {
        let value = &found.captures["VALUE"];
        if self.source[value.clone()].starts_with('{') {
            return value.start + 1..value.end - 1;
        }
        let args = found.captures.get("ARGS").unwrap_or(value);
        let inner = args.start + 1..args.end - 1;
        let text = &self.source[inner.clone()];
        let trimmed = text.trim();
        if trimmed.starts_with('{') && trimmed.ends_with('}') {
            let start = inner.start + (text.len() - text.trim_start().len());
            return start + 1..start + trimmed.len() - 1;
        }
        inner
    }

    fn elements(
        &self,
        id: NodeId,
    ) -> Option<(std::ops::Range<usize>, Vec<std::ops::Range<usize>>)> {
        let found = self.single(id)?;
        let region = self.initialiser_region(found);
        Some((region.clone(), list_elements(self.source, region)))
    }

    fn append_elements(&mut self, id: NodeId, added: &[String]) {
        let Some((region, elements)) = self.elements(id) else {
            return;
        };
        let origin = self.graph.nodes[id].origin.clone();
        let removed: Vec<String> = self.graph.nodes[id]
            .actions
            .iter()
            .filter_map(|a| match a {
                Action::RemoveElements(names) => Some(names.iter().map(|n| collapse_list(n))),
                _ => None,
            })
            .flatten()
            .collect();
        // After the last element, removed or not, as removing one takes the
        // comma before it; at the start if none remains.
        let kept =
            elements.iter().any(|e| !removed.contains(&collapse_list(&self.source[e.clone()])));
        let (range, text) = match elements.last() {
            Some(last) if kept => append_to_list(self.source, last, added),
            _ => (region.start..region.start, added.join(", ")),
        };
        self.edit(range, text, Some(id), &origin);
    }

    fn remove_elements(&mut self, id: NodeId, names: &[String]) {
        let Some((_, elements)) = self.elements(id) else {
            return;
        };
        let origin = self.graph.nodes[id].origin.clone();
        for name in names {
            let wanted = collapse_list(name);
            match elements.iter().position(|e| collapse_list(&self.source[e.clone()]) == wanted) {
                Some(position) => {
                    let range = element_removal(&elements, position);
                    self.edit(range, String::new(), Some(id), &origin);
                }
                None => self.resolution.conflicts.push((id, format!("has no element `{wanted}`"))),
            }
        }
    }

    fn replace_elements(&mut self, id: NodeId, replaced: &[(String, String)]) {
        let Some((_, elements)) = self.elements(id) else {
            return;
        };
        let origin = self.graph.nodes[id].origin.clone();
        for (old, new) in replaced {
            let wanted = collapse_list(old);
            match elements.iter().find(|e| collapse_list(&self.source[(*e).clone()]) == wanted) {
                Some(element) => self.edit(element.clone(), new.clone(), Some(id), &origin),
                None => self.resolution.conflicts.push((id, format!("has no element `{wanted}`"))),
            }
        }
    }

    fn append_member(&mut self, section: NodeId, blocks: &[String]) {
        let graph = self.graph;
        let node = &graph.nodes[section];
        let type_id = node.parent.expect("sections have a type");
        let Some(binding) = self.single(section).map(|m| m.range.clone()) else {
            self.create_section(section, &blocks.join("\n"));
            return;
        };
        let Some(type_match) = self.single(type_id).cloned() else {
            return;
        };
        // Before the next section, a blank line apart, one column in from
        // its specifier.
        let next = self
            .matches_of(&access_id(graph, type_id))
            .iter()
            .map(|m| m.range.start)
            .filter(|&start| {
                type_match.range.start <= start
                    && start < type_match.range.end
                    && start > binding.end
            })
            .min();
        if let Some(next) = next {
            let at = self.line_start(next);
            let member = format!("{} ", line_indent(self.source, next));
            let text: String =
                blocks.iter().map(|code| format!("{}\n\n", indent_lines(code, &member))).collect();
            self.edit(at..at, text, Some(type_id), &node.origin);
            return;
        }
        // Or, as the last section, before the type's closing brace.
        let Some(body) = type_match.captures.get("BODY") else {
            return;
        };
        let close = body.end - 1;
        let at = self.line_start(close);
        let member = format!("{}  ", line_indent(self.source, close));
        let text: String =
            blocks.iter().map(|code| format!("{}\n", indent_lines(code, &member))).collect();
        self.edit(at..at, text, Some(type_id), &node.origin);
    }

    /// Opens a new section with `code`, before the type's private one.
    fn create_section(&mut self, section: NodeId, code: &str) {
        let graph = self.graph;
        let node = &graph.nodes[section];
        if !node.creatable {
            return;
        }
        let type_id = node.parent.expect("sections have a type");
        let Some(private) = graph.child(type_id, Kind::Section, "private") else {
            return;
        };
        let Some(at) = self.single(private).map(|m| m.range.start) else {
            return;
        };
        let indent = line_indent(self.source, at);
        let members = indent_lines(code, &format!("{indent} "));
        // A second action on the same new section joins its members.
        if let Some(existing) =
            self.resolution.edits.iter_mut().find(|e| e.creates == Some(section))
        {
            let tail = format!("\n\n{indent}");
            let head = existing.text.strip_suffix(&tail).expect("built below").to_owned();
            existing.text = format!("{head}\n{members}{tail}");
            existing.made_by.push(self.current);
            return;
        }
        let text = format!("{}:\n{members}\n\n{indent}", node.name);
        let made_by = vec![self.current];
        self.resolution.edits.push(Edit {
            range: at..at,
            text,
            within: Some(type_id),
            creates: Some(section),
            made_by,
            origin: node.origin.clone(),
        });
    }
}

/// A `BASE_FEATURE` defining `name`, from its indentation to its `);`. The
/// groups are the indentation, the name, any arguments before the default,
/// the whitespace before the default, and the closing `);`.
fn feature_pattern(name: &str) -> regex::Regex {
    regex::Regex::new(&format!(
        r"([ \t]*)BASE_FEATURE\((\s*{}\s*,)([^;]*,)?(\s*)[^;]*?(\);)",
        regex::escape(name)
    ))
    .expect("the pattern is valid")
}

/// What a scope read from the text matches: a conditional's branches, a
/// macro list or a metadata block; `None` for any other scope.
fn text_scope(node: &crate::graph::Node, source: &str) -> Option<Vec<std::ops::Range<usize>>> {
    Some(match node.kind {
        Kind::PpIf => preprocessor::branches(source)
            .into_iter()
            .filter(|b| {
                collapse_list(&source[b.directive.argument.clone()].replace("\\\n", " "))
                    == node.name
            })
            .map(|b| b.range)
            .collect(),
        Kind::MacroList => {
            preprocessor::macro_lists(source, &node.name).into_iter().map(|m| m.range).collect()
        }
        Kind::Metadata => preprocessor::metadata(source, &node.name),
        _ => return None,
    })
}

/// Records, on a resolution of `file`, what each node matched in `source`
/// and the edits its actions make.
pub fn resolve(
    ast_grep: &AstGrep,
    language: &str,
    graph: &Graph,
    file: &str,
    source: &str,
    matches: &Matches,
) -> Result<Resolution> {
    let mut resolver = Resolver {
        ast_grep,
        language,
        graph,
        source,
        matches,
        resolution: Resolution::default(),
        current: (0, 0),
    };
    let nodes: Vec<NodeId> = graph
        .file_nodes(file)
        .into_iter()
        .filter(|&id| !graph.nodes[id].kind.is_shared())
        .collect();
    for &id in &nodes {
        if graph.nodes[id].kind == Kind::Includes {
            // The whole file: the preamble it adds to is found per header.
            resolver.resolution.bindings.insert(id, std::iter::once(0..source.len()).collect());
        } else if graph.nodes[id].kind == Kind::Feature {
            let found = feature_pattern(&graph.nodes[id].name)
                .find_iter(source)
                .map(|m| m.range())
                .collect();
            resolver.bind_ranges(id, found);
        } else if let Some(found) = text_scope(&graph.nodes[id], source) {
            resolver.bind_ranges(id, found);
        } else {
            resolver.bind(id);
        }
    }
    for &id in &nodes {
        resolver.plan(id);
    }
    Ok(resolver.resolution)
}

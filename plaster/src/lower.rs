// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Phase 3: lowers a file's declarations to a batch of ast-grep matchers and
//! the edits anchored on them. Lowering never reads upstream; a choice that
//! depends on upstream (use an existing `protected:` or create one) is
//! lowered to alternatives the executor picks between.

use anyhow::{Result, bail};
use serde_json::{Value, json};

use crate::batch::{Anchor, Batch, Edit, Expect, IndentOf, Matcher, Position, Segment};
use crate::decl::{Action, Decl, Kind};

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

struct Lowering {
    matchers: Vec<Matcher>,
    edits: Vec<Edit>,
}

impl Lowering {
    fn matcher(&mut self, matcher: Matcher) -> String {
        let id = matcher.id.clone();
        if !self.matchers.iter().any(|m| m.id == id) {
            self.matchers.push(matcher);
        }
        id
    }

    fn lower_type(&mut self, decl: &Decl) -> Result<()> {
        let id = format!("type_{}", decl.name);
        let rule = json!({
            "kind": "class_specifier",
            "all": [
                {"has": {"field": "name", "regex": exact(&decl.name)}},
                {"has": {"field": "body", "kind": "field_declaration_list"}},
            ],
        });
        self.matcher(matcher(&id, None, Expect::One, false, decl, rule));

        for action in &decl.actions {
            match action {
                Action::Rename(rename) => self.rename(&id, decl, rename),
                Action::Friend(friend) => {
                    let private = self.section_matcher(&id, "private", decl);
                    self.edits.push(Edit::Insert {
                        at: after_colon(&private),
                        text: vec![
                            newlines(1),
                            indent(IndentOf::NextLine),
                            text(&format!("friend {friend};")),
                        ],
                        origin: decl.origin.clone(),
                    });
                }
                other => bail!("{}: cxx.type does not take {other:?}", decl.origin),
            }
        }
        for child in &decl.children {
            match child.kind {
                Kind::Method => self.lower_method(&id, child)?,
                Kind::Section => self.lower_section(&id, child)?,
                Kind::Type => bail!("{}: nested types are not supported yet", child.origin),
            }
        }
        Ok(())
    }

    /// Renames the type: every code token spelling its name, file-wide, so
    /// out-of-line definitions and uses outside the class follow.
    fn rename(&mut self, type_id: &str, decl: &Decl, rename: &str) {
        let rule = json!({
            "regex": exact(&decl.name),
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
        });
        let id = format!("{type_id}__name_tokens");
        self.matcher(matcher(&id, None, Expect::AtLeastOne, false, decl, rule));
        self.edits.push(Edit::Replace {
            matcher: id,
            text: vec![text(rename)],
            origin: decl.origin.clone(),
        });
    }

    /// The first `access:` specifier directly in the type.
    fn section_matcher(&mut self, type_id: &str, access: &str, decl: &Decl) -> String {
        let rule = json!({
            "kind": "access_specifier",
            "regex": exact(access),
            "inside": {
                "kind": "field_declaration_list",
                "inside": {"matches": type_id},
            },
        });
        let id = format!("{type_id}__{access}");
        self.matcher(matcher(&id, Some(type_id), Expect::Any, true, decl, rule))
    }

    fn lower_method(&mut self, type_id: &str, decl: &Decl) -> Result<()> {
        let id = format!("{type_id}__method_{}", decl.name);
        let mut all = vec![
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
                "has": {"field": "declarator", "regex": exact(&decl.name)},
            }}),
        ];
        for action in &decl.actions {
            match action {
                Action::MakeVirtual => {
                    // `virtual` goes before the return type, or before the
                    // declarator of a destructor, which has none.
                    all.push(json!({"any": [
                        {"has": {"field": "type", "pattern": "$VIRTUAL_AT"}},
                        {"all": [
                            {"not": {"has": {"field": "type", "pattern": "$_"}}},
                            {"has": {"field": "declarator", "pattern": "$VIRTUAL_AT"}},
                        ]},
                    ]}));
                    self.edits.push(Edit::Insert {
                        at: Anchor {
                            matcher: id.clone(),
                            capture: Some("VIRTUAL_AT".to_owned()),
                            position: Position::Start,
                            past: None,
                        },
                        text: vec![text("virtual ")],
                        origin: decl.origin.clone(),
                    });
                }
                other => bail!("{}: cxx.method does not take {other:?}", decl.origin),
            }
        }
        let rule = json!({
            "all": all,
            "inside": {"matches": type_id, "stopBy": "end"},
        });
        // Registered before the edits referring to it are resolved, so
        // insertion order is only cosmetic.
        self.matchers
            .push(matcher(&id, Some(type_id), Expect::One, false, decl, rule));
        Ok(())
    }

    fn lower_section(&mut self, type_id: &str, decl: &Decl) -> Result<()> {
        for action in &decl.actions {
            let Action::AddMember(code) = action else {
                bail!("{}: cxx.section does not take {action:?}", decl.origin);
            };
            let protected = self.section_matcher(type_id, "protected", decl);
            let private = self.section_matcher(type_id, "private", decl);
            self.edits.push(Edit::FirstOf {
                alternatives: vec![
                    // Append to the existing protected section's head.
                    Edit::Insert {
                        at: after_colon(&protected),
                        text: vec![newlines(1), indent(IndentOf::NextLine), text(code)],
                        origin: decl.origin.clone(),
                    },
                    // Open a protected section before the private one.
                    Edit::Insert {
                        at: Anchor {
                            matcher: private,
                            capture: None,
                            position: Position::Start,
                            past: None,
                        },
                        text: vec![
                            text("protected:"),
                            newlines(1),
                            indent(IndentOf::NextLine),
                            text(code),
                            newlines(2),
                            indent(IndentOf::Line),
                        ],
                        origin: decl.origin.clone(),
                    },
                ],
            });
        }
        Ok(())
    }
}

fn matcher(
    id: &str,
    inside: Option<&str>,
    expect: Expect,
    first: bool,
    decl: &Decl,
    rule: Value,
) -> Matcher {
    Matcher {
        id: id.to_owned(),
        inside: inside.map(str::to_owned),
        expect,
        first,
        origin: decl.origin.clone(),
        rule: to_yaml(rule),
    }
}

/// Converts a rule written with `json!` to YAML, keeping key order.
fn to_yaml(value: Value) -> serde_yaml::Value {
    match value {
        Value::Null => serde_yaml::Value::Null,
        Value::Bool(b) => b.into(),
        Value::Number(n) => match n.as_i64() {
            Some(i) => i.into(),
            None => n.as_f64().expect("rules hold plain numbers").into(),
        },
        Value::String(s) => s.into(),
        Value::Array(items) => items.into_iter().map(to_yaml).collect(),
        Value::Object(map) => serde_yaml::Value::Mapping(
            map.into_iter().map(|(k, v)| (k.into(), to_yaml(v))).collect(),
        ),
    }
}

fn after_colon(matcher: &str) -> Anchor {
    Anchor {
        matcher: matcher.to_owned(),
        capture: None,
        position: Position::End,
        past: Some(":".to_owned()),
    }
}

fn text(text: &str) -> Segment {
    Segment::Text(text.to_owned())
}

fn newlines(newlines: usize) -> Segment {
    Segment::Newlines { newlines }
}

fn indent(of: IndentOf) -> Segment {
    Segment::Indent { indent: of }
}

/// Lowers the declarations of the plaster for upstream `file`.
pub fn lower(file: &str, decls: &[Decl]) -> Result<Batch> {
    let mut lowering = Lowering {
        matchers: Vec::new(),
        edits: Vec::new(),
    };
    for decl in decls {
        match decl.kind {
            Kind::Type => lowering.lower_type(decl)?,
            _ => bail!("{}: {} must be inside cxx.type", decl.origin, decl.kind.as_str()),
        }
    }
    Ok(Batch {
        file: file.to_owned(),
        language: "cpp".to_owned(),
        matchers: lowering.matchers,
        edits: lowering.edits,
    })
}

// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Runs rules through the vendored ast-grep binary.

use std::collections::HashMap;
use std::io::Write;
use std::ops::Range;
use std::path::PathBuf;
use std::process::{Command, Stdio};

use anyhow::{ensure, Context, Result};
use serde::Deserialize;

use crate::language::Language;

/// The ast-grep binary and the project config that registers its custom
/// languages.
pub struct AstGrep {
    /// The ast-grep executable.
    pub binary: PathBuf,
    /// The `sgconfig.yml` registering its custom languages.
    pub config: PathBuf,
}

/// An ast-grep rule object, under an id. Rules of one scan may refer to each
/// other with `matches: <id>`.
#[derive(Clone, Debug)]
pub struct Rule {
    /// The id matches are reported under, and other rules refer to it by.
    pub id: String,
    /// The rule object, as YAML.
    pub rule: serde_yaml::Value,
    /// Named sub-rules only this rule uses, by `matches`.
    pub utils: Vec<(String, serde_yaml::Value)>,
}

impl Rule {
    /// A rule under `id`, from a rule object written with `json!`.
    pub fn new(id: &str, rule: serde_json::Value) -> Rule {
        Rule { id: id.to_owned(), rule: to_yaml(rule), utils: Vec::new() }
    }
}

/// Converts a rule written with `json!` to YAML, keeping key order.
pub fn to_yaml(value: serde_json::Value) -> serde_yaml::Value {
    use serde_json::Value as J;
    match value {
        J::Null => serde_yaml::Value::Null,
        J::Bool(b) => b.into(),
        J::Number(n) => match n.as_i64() {
            Some(i) => i.into(),
            None => n.as_f64().expect("rules hold plain numbers").into(),
        },
        J::String(s) => s.into(),
        J::Array(items) => items.into_iter().map(to_yaml).collect(),
        J::Object(map) => serde_yaml::Value::Mapping(
            map.into_iter().map(|(k, v)| (k.into(), to_yaml(v))).collect(),
        ),
    }
}

/// Where a rule matched, with what its metavariables captured.
#[derive(Clone, Debug)]
pub struct Match {
    /// The span matched.
    pub range: Range<usize>,
    /// What each `$NAME` metavariable matched.
    pub captures: HashMap<String, Range<usize>>,
    /// What each `$$$` metavariable matched, a node at a time.
    pub multi: HashMap<String, Vec<Range<usize>>>,
}

/// Each rule's matches, in source order.
pub type Matches = HashMap<String, Vec<Match>>;

#[derive(Deserialize)]
struct JsonMatch {
    #[serde(rename = "ruleId")]
    rule_id: String,
    range: JsonRange,
    #[serde(rename = "metaVariables", default)]
    meta_variables: JsonMetaVariables,
}

#[derive(Deserialize)]
struct JsonRange {
    #[serde(rename = "byteOffset")]
    byte_offset: JsonOffsets,
}

#[derive(Deserialize)]
struct JsonOffsets {
    start: usize,
    end: usize,
}

#[derive(Default, Deserialize)]
struct JsonMetaVariables {
    single: HashMap<String, JsonCapture>,
    #[serde(default)]
    multi: HashMap<String, Vec<JsonCapture>>,
}

#[derive(Deserialize)]
struct JsonCapture {
    range: JsonRange,
}

/// The ids `value` refers to with `matches`.
fn referenced(value: &serde_yaml::Value, found: &mut Vec<String>) {
    match value {
        serde_yaml::Value::Mapping(map) => {
            for (key, value) in map {
                if key.as_str() == Some("matches")
                    && let Some(id) = value.as_str()
                {
                    found.push(id.to_owned());
                }
                referenced(value, found);
            }
        }
        serde_yaml::Value::Sequence(items) => items.iter().for_each(|v| referenced(v, found)),
        _ => {}
    }
}

/// The inline rule documents for `rules`, as `ast-grep scan` reads them.
/// Each carries only the utils it refers to, directly or through others.
pub fn documents(language: Language, rules: &[Rule]) -> Result<String> {
    let by_id: std::collections::HashMap<&str, &Rule> =
        rules.iter().map(|r| (r.id.as_str(), r)).collect();
    let mut documents = Vec::new();
    for rule in rules {
        let mut utils = serde_yaml::Mapping::new();
        for (name, util) in &rule.utils {
            utils.insert(name.clone().into(), util.clone());
        }
        let mut pending = Vec::new();
        referenced(&rule.rule, &mut pending);
        while let Some(id) = pending.pop() {
            if utils.contains_key(id.as_str()) {
                continue;
            }
            if let Some(util) = by_id.get(id.as_str()) {
                referenced(&util.rule, &mut pending);
                utils.insert(id.into(), util.rule.clone());
            }
        }
        let mut document = serde_yaml::Mapping::new();
        document.insert("id".into(), rule.id.clone().into());
        document.insert("language".into(), language.grammar().into());
        if !utils.is_empty() {
            document.insert("utils".into(), utils.into());
        }
        document.insert("rule".into(), rule.rule.clone());
        documents.push(serde_yaml::to_string(&document)?);
    }
    Ok(documents.join("---\n"))
}

impl AstGrep {
    /// Runs every rule over `source` in one scan.
    pub fn scan(&self, language: Language, rules: &[Rule], source: &str) -> Result<Matches> {
        if rules.is_empty() {
            return Ok(Matches::new());
        }
        let output = self.run(&documents(language, rules)?, source)?;
        let mut matches: Matches = rules.iter().map(|r| (r.id.clone(), Vec::new())).collect();
        for line in output.lines() {
            let found: JsonMatch = serde_json::from_str(line)
                .with_context(|| format!("parsing ast-grep output: {line}"))?;
            let range = |capture: JsonCapture| {
                let offsets = capture.range.byte_offset;
                offsets.start..offsets.end
            };
            let captures =
                found.meta_variables.single.into_iter().map(|(n, c)| (n, range(c))).collect();
            let multi = found
                .meta_variables
                .multi
                .into_iter()
                .map(|(n, all)| (n, all.into_iter().map(range).collect()))
                .collect();
            let offsets = found.range.byte_offset;
            matches.entry(found.rule_id).or_default().push(Match {
                range: offsets.start..offsets.end,
                captures,
                multi,
            });
        }
        for list in matches.values_mut() {
            list.sort_by_key(|m| (m.range.start, m.range.end));
        }
        Ok(matches)
    }

    fn run(&self, rules: &str, source: &str) -> Result<String> {
        let mut child = Command::new(&self.binary)
            .arg("scan")
            .arg("--config")
            .arg(&self.config)
            .arg("--inline-rules")
            .arg(rules)
            .arg("--stdin")
            .arg("--json=stream")
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .with_context(|| format!("running {}", self.binary.display()))?;
        child.stdin.take().expect("stdin is piped").write_all(source.as_bytes())?;
        let output = child.wait_with_output()?;
        ensure!(
            output.status.success(),
            "ast-grep failed: {}",
            String::from_utf8_lossy(&output.stderr)
        );
        Ok(String::from_utf8(output.stdout)?)
    }
}

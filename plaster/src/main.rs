// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Prototype of plaster's Starlark frontend.

use std::path::Path;

use anyhow::{Context, Result, bail};
use starlark::environment::{Globals, GlobalsBuilder, Module};
use starlark::eval::Evaluator;
use starlark::starlark_module;
use starlark::syntax::{AstModule, Dialect};

/// The dialect for plaster files: standard Starlark without `def`, `lambda`
/// or load re-exports.
fn plaster_dialect() -> Dialect {
    Dialect {
        enable_def: false,
        enable_lambda: false,
        enable_load_reexport: false,
        ..Dialect::Standard
    }
}

#[starlark_module]
fn plaster_globals(builder: &mut GlobalsBuilder) {
    fn hello(name: &str) -> anyhow::Result<String> {
        Ok(format!("Hello, {name}!"))
    }
}

fn globals() -> Globals {
    GlobalsBuilder::standard().with(plaster_globals).build()
}

/// Evaluates `source` as the plaster file `filename`, returning the value of
/// its last statement rendered as a string.
fn evaluate(filename: &str, source: String) -> Result<String> {
    let ast = AstModule::parse(filename, source, &plaster_dialect())
        .map_err(|e| e.into_anyhow())?;
    let globals = globals();
    Module::with_temp_heap(|module| {
        let mut eval = Evaluator::new(&module);
        let value = eval
            .eval_module(ast, &globals)
            .map_err(|e| e.into_anyhow())?;
        Ok(value.to_str())
    })
}

fn main() -> Result<()> {
    let args: Vec<String> = std::env::args().collect();
    let [_, command, path] = args.as_slice() else {
        bail!("usage: plaster eval FILE.star");
    };
    if command != "eval" {
        bail!("unknown command `{command}`");
    }
    let source = std::fs::read_to_string(Path::new(path))
        .with_context(|| format!("reading {path}"))?;
    println!("{}", evaluate(path, source)?);
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn calls_a_native_global() {
        let result = evaluate("hello.star", r#"hello("plaster")"#.to_owned());
        assert_eq!(result.unwrap(), "Hello, plaster!");
    }

    #[test]
    fn rejects_def() {
        let source = "def f():\n    return 1\n".to_owned();
        let error = evaluate("def.star", source).unwrap_err();
        assert!(error.to_string().contains("def"), "{error}");
    }
}

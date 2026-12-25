// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Declarations: the scopes and actions a plaster file declares, independent
//! of the Starlark frontend that produces them.

use std::fmt;
use std::sync::Arc;

use allocative::Allocative;

use crate::language::Language;

/// Where a plaster declares something: the position of the call in its
/// `.star` file, shown as `file:line:column`.
#[derive(Clone, Debug, PartialEq, Eq, Allocative)]
pub struct Origin {
    /// The `.star` file, shared by every call in it.
    pub file: Arc<str>,
    /// The call's line, from 1.
    pub line: usize,
    /// The call's column, from 1.
    pub column: usize,
}

impl fmt::Display for Origin {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "{}:{}:{}", self.file, self.line, self.column)
    }
}

/// Code a plaster puts on lines of its own (statements, members, cases or
/// blocks) as written, without the indentation its lines share. It takes
/// the indentation of where it goes. Code within a line, such as an
/// argument or a condition, is a plain string.
#[derive(Clone, Debug, PartialEq, Eq, Allocative)]
pub struct Code(String);

impl Code {
    /// The code `text`.
    pub fn new(text: impl Into<String>) -> Code {
        Code(text.into())
    }

    /// The code as written.
    pub fn as_str(&self) -> &str {
        &self.0
    }

    /// `blocks` one after another, each on lines of its own.
    pub fn joined(blocks: &[Code]) -> Code {
        Code(blocks.iter().map(Code::as_str).collect::<Vec<_>>().join("\n"))
    }

    /// The code with `indent` before each of its non-blank lines.
    pub fn indented(&self, indent: &str) -> String {
        crate::lines::indent_lines(&self.0, indent)
    }
}

/// What a scope matches: one per scope the vocabulary declares, by the
/// language whose files it is declared for.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Allocative)]
pub enum Kind {
    /// A C++ scope.
    Cxx(CxxKind),
    /// A Java scope.
    Java(JavaKind),
    /// A TypeScript scope.
    Ts(TsKind),
    /// A Python scope.
    Py(PyKind),
    /// A GN scope.
    Gn(GnKind),
    /// A JSON5 scope.
    Json5(Json5Kind),
    /// A scope of a file as text, in any language.
    Text(TextKind),
    /// A whole token within the enclosing scope, outside strings and comments.
    Token,
    /// A regex, matched within the enclosing scope or the whole file.
    Regex,
}

/// What a C++ scope matches.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Allocative)]
pub enum CxxKind {
    /// A class, struct or union.
    Type,
    /// A struct, which `cxx.struct` matches alone.
    Struct,
    /// A union, which `cxx.union` matches alone.
    Union,
    /// A method declared in its type.
    Method,
    /// An access section of a type: `public`, `protected` or `private`.
    Section,
    /// A function's definition: a free function, or `Class::Method` out of
    /// line.
    Function,
    /// A `BASE_FEATURE` definition, by the feature's name.
    Feature,
    /// The includes a source opens with.
    Includes,
    /// A named enum.
    Enum,
    /// A name's tokens across the file, whether or not it is defined there.
    Name,
    /// A C++ namespace, by name; `""` is the anonymous namespace.
    Namespace,
    /// A C++ statement, by its text or the start of it.
    Statement,
    /// A C++ `if`, by its condition.
    Condition,
    /// A C++ call, by its callee, qualified by an argument.
    Call,
    /// The sites constructing a C++ type: `std::make_unique<T>(...)` and
    /// its kin, and `new T(...)`.
    Construction,
    /// A C++ `switch`, by what it switches on.
    Switch,
    /// A case of a C++ `switch`, by its label.
    Case,
    /// The braced list a C++ variable is initialised with.
    Initialiser,
    /// A lambda bound to a C++ variable.
    Closure,
    /// A data member of a C++ type.
    Field,
    /// A branch of a C++ preprocessor conditional, by its condition.
    PpIf,
    /// An X-macro list: a `#define` whose lines are its entries.
    MacroList,
    /// A Views `BEGIN_METADATA ... END_METADATA` block, by its class.
    Metadata,
    /// A C++ `static_assert`, by what its condition contains.
    StaticAssert,
    /// A constructor declared in the enclosing C++ type.
    Constructor,
    /// The destructor declared in the enclosing C++ type.
    Destructor,
    /// The `else` branch of a C++ `if`, by the `if`'s condition.
    Else,
    /// A C++ `for` or `while` loop, by its header.
    Loop,
}

impl CxxKind {
    /// Whether the kind is a class-like declaration.
    pub fn is_type(self) -> bool {
        matches!(self, CxxKind::Type | CxxKind::Struct | CxxKind::Union)
    }

    /// The call declaring the kind, e.g. `"cxx.type"`.
    pub fn as_str(self) -> &'static str {
        match self {
            CxxKind::Type => "cxx.type",
            CxxKind::Struct => "cxx.struct",
            CxxKind::Union => "cxx.union",
            CxxKind::Method => "cxx.method",
            CxxKind::Section => "cxx.section",
            CxxKind::Function => "cxx.function",
            CxxKind::Feature => "cxx.feature",
            CxxKind::Includes => "cxx.includes",
            CxxKind::Enum => "cxx.enum",
            CxxKind::Name => "cxx.name",
            CxxKind::Namespace => "cxx.namespace",
            CxxKind::Statement => "cxx.statement",
            CxxKind::Condition => "cxx.condition",
            CxxKind::Call => "cxx.call",
            CxxKind::Construction => "cxx.construction",
            CxxKind::Switch => "cxx.switch",
            CxxKind::Case => "cxx.case",
            CxxKind::Initialiser => "cxx.initialiser",
            CxxKind::Closure => "cxx.closure",
            CxxKind::Field => "cxx.field",
            CxxKind::PpIf => "cxx.pp_if",
            CxxKind::MacroList => "cxx.macro_list",
            CxxKind::Metadata => "cxx.metadata",
            CxxKind::StaticAssert => "cxx.static_assert",
            CxxKind::Constructor => "cxx.constructor",
            CxxKind::Destructor => "cxx.destructor",
            CxxKind::Else => "cxx.else_of",
            CxxKind::Loop => "cxx.loop",
        }
    }
}

/// What a Java scope matches.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Allocative)]
pub enum JavaKind {
    /// A Java file's imports.
    Imports,
    /// A Java class, interface, enum, record or annotation type.
    Type,
    /// A Java method, qualified by its parameter types.
    Method,
    /// A Java constructor, qualified by its parameter types.
    Constructor,
    /// A Java field.
    Field,
    /// A Java enum.
    Enum,
    /// An `@IntDef` annotation type with its constants.
    IntDef,
    /// An anonymous class, by the type it instantiates.
    Anonymous,
    /// The sites constructing a type: `new X(...)` and `X::new`.
    Construction,
    /// A Java method call, by its callee, qualified by an argument.
    Call,
    /// A Java statement, by its text.
    Statement,
    /// A Java `if`, by its condition.
    Condition,
    /// The array or `List.of(...)` a Java variable is initialised with.
    Initialiser,
    /// A Java `switch`, by what it switches on.
    Switch,
    /// A case of a Java `switch`, by one of its labels.
    Case,
    /// A Java type's `static { ... }` block.
    StaticBlock,
    /// An annotation on the enclosing Java declaration, by its name.
    Annotation,
}

impl JavaKind {
    /// The call declaring the kind, e.g. `"java.imports"`.
    pub fn as_str(self) -> &'static str {
        match self {
            JavaKind::Imports => "java.imports",
            JavaKind::Type => "java.type",
            JavaKind::Method => "java.method",
            JavaKind::Constructor => "java.constructor",
            JavaKind::Field => "java.field",
            JavaKind::Enum => "java.enum",
            JavaKind::IntDef => "java.intdef",
            JavaKind::Anonymous => "java.anonymous",
            JavaKind::Construction => "java.construction",
            JavaKind::Call => "java.call",
            JavaKind::Statement => "java.statement",
            JavaKind::Condition => "java.condition",
            JavaKind::Initialiser => "java.initialiser",
            JavaKind::Switch => "java.switch",
            JavaKind::Case => "java.case",
            JavaKind::StaticBlock => "java.static_block",
            JavaKind::Annotation => "java.annotation",
        }
    }
}

/// What a TypeScript scope matches.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Allocative)]
pub enum TsKind {
    /// A TypeScript file's imports.
    Imports,
    /// A TypeScript call, by its callee, qualified by an argument.
    Call,
    /// A TypeScript class.
    Type,
    /// A method of a TypeScript class, including getters and statics.
    Method,
    /// The object a class's `static get properties()` returns.
    Properties,
    /// A TypeScript interface.
    Interface,
    /// A TypeScript enum.
    Enum,
    /// A TypeScript `const`, `let` or `var`, by the name it declares.
    Variable,
    /// A TypeScript function declaration.
    Function,
    /// A key of an object literal.
    ObjectKey,
    /// A TypeScript statement, by its text or the start of it.
    Statement,
}

impl TsKind {
    /// The call declaring the kind, e.g. `"ts.imports"`.
    pub fn as_str(self) -> &'static str {
        match self {
            TsKind::Imports => "ts.imports",
            TsKind::Call => "ts.call",
            TsKind::Type => "ts.type",
            TsKind::Method => "ts.method",
            TsKind::Properties => "ts.properties",
            TsKind::Interface => "ts.interface",
            TsKind::Enum => "ts.enum",
            TsKind::Variable => "ts.variable",
            TsKind::Function => "ts.function",
            TsKind::ObjectKey => "ts.object_key",
            TsKind::Statement => "ts.statement",
        }
    }
}

/// What a Python scope matches.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Allocative)]
pub enum PyKind {
    /// A Python file, which loads Brave's `chromium_src` override.
    Override,
    /// A Python file's imports.
    Imports,
    /// A Python class.
    Type,
    /// A Python function at the top level.
    Function,
    /// A method of a Python class.
    Method,
    /// A Python assignment, augmented or not, by its target.
    Assignment,
    /// A Python call, by its callee, qualified by an argument.
    Call,
    /// A key of a Python dict literal.
    DictKey,
    /// A dict literal in a list, by the value of a key, qualified by the
    /// key.
    Entry,
    /// A Python `if`, by its condition.
    Condition,
    /// A Python file's `if __name__ == '__main__':`.
    MainGuard,
    /// A Python statement, by its text or the start of it.
    Statement,
}

impl PyKind {
    /// The call declaring the kind, e.g. `"py.inline_chromium_src_override"`.
    pub fn as_str(self) -> &'static str {
        match self {
            PyKind::Override => "py.inline_chromium_src_override",
            PyKind::Imports => "py.imports",
            PyKind::Type => "py.type",
            PyKind::Function => "py.function",
            PyKind::Method => "py.method",
            PyKind::Assignment => "py.assignment",
            PyKind::Call => "py.call",
            PyKind::DictKey => "py.dict_key",
            PyKind::Entry => "py.entry",
            PyKind::Condition => "py.condition",
            PyKind::MainGuard => "py.main_guard",
            PyKind::Statement => "py.statement",
        }
    }
}

/// What a GN scope matches.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Allocative)]
pub enum GnKind {
    /// A GN target, by the name it is declared with.
    Target,
    /// A GN `template()`, by name.
    Template,
    /// An `if` block directly in a GN target, by its condition.
    Condition,
    /// A GN file's imports.
    Imports,
    /// A GN variable the file assigns at the top level, or one an import
    /// supplies.
    Variable,
}

impl GnKind {
    /// The call declaring the kind, e.g. `"gn.target"`.
    pub fn as_str(self) -> &'static str {
        match self {
            GnKind::Target => "gn.target",
            GnKind::Template => "gn.template",
            GnKind::Condition => "gn.condition",
            GnKind::Imports => "gn.imports",
            GnKind::Variable => "gn.variable",
        }
    }
}

/// What a JSON5 scope matches.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Allocative)]
pub enum Json5Kind {
    /// An entry of a JSON5 list, by its `name`.
    Entry,
    /// A list a JSON5 file's top-level object holds, by its key.
    List,
}

impl Json5Kind {
    /// The call declaring the kind, e.g. `"json5.entry"`.
    pub fn as_str(self) -> &'static str {
        match self {
            Json5Kind::Entry => "json5.entry",
            Json5Kind::List => "json5.list",
        }
    }
}

/// What a text scope matches.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Allocative)]
pub enum TextKind {
    /// Text within the enclosing scope, a literal or a pattern, code goes
    /// beside.
    Anchor,
    /// A file as text.
    File,
    /// A line, by its text, whitespace aside.
    Line,
    /// The lines from the one holding a start text to the one holding an end
    /// text.
    Region,
}

impl TextKind {
    /// The call declaring the kind, e.g. `"anchor"`.
    pub fn as_str(self) -> &'static str {
        match self {
            TextKind::Anchor => "anchor",
            TextKind::File => "text.file",
            TextKind::Line => "text.line",
            TextKind::Region => "text.region",
        }
    }
}

/// The C++ scopes code is found in, and the top level of the file.
const CXX_CODE: &[Option<Kind>] = &[
    None,
    Some(Kind::Cxx(CxxKind::Namespace)),
    Some(Kind::Cxx(CxxKind::Type)),
    Some(Kind::Cxx(CxxKind::Struct)),
    Some(Kind::Cxx(CxxKind::Union)),
    Some(Kind::Cxx(CxxKind::Method)),
    Some(Kind::Cxx(CxxKind::Function)),
    Some(Kind::Cxx(CxxKind::Field)),
    Some(Kind::Cxx(CxxKind::Closure)),
    Some(Kind::Cxx(CxxKind::Condition)),
    Some(Kind::Cxx(CxxKind::Case)),
    Some(Kind::Cxx(CxxKind::Call)),
    Some(Kind::Cxx(CxxKind::Statement)),
    Some(Kind::Cxx(CxxKind::Initialiser)),
    Some(Kind::Cxx(CxxKind::Else)),
    Some(Kind::Cxx(CxxKind::Loop)),
];

/// The Java scopes code is found in, and the top level of the file.
const JAVA_CODE: &[Option<Kind>] = &[
    None,
    Some(Kind::Java(JavaKind::Type)),
    Some(Kind::Java(JavaKind::Enum)),
    Some(Kind::Java(JavaKind::Method)),
    Some(Kind::Java(JavaKind::Constructor)),
    Some(Kind::Java(JavaKind::Field)),
    Some(Kind::Java(JavaKind::Anonymous)),
    Some(Kind::Java(JavaKind::StaticBlock)),
    Some(Kind::Java(JavaKind::Condition)),
    Some(Kind::Java(JavaKind::Case)),
    Some(Kind::Java(JavaKind::Call)),
    Some(Kind::Java(JavaKind::Statement)),
    Some(Kind::Java(JavaKind::Initialiser)),
];

/// The TypeScript scopes code is found in, and the top level of the file.
const TS_CODE: &[Option<Kind>] = &[
    None,
    Some(Kind::Ts(TsKind::Method)),
    Some(Kind::Ts(TsKind::Function)),
    Some(Kind::Ts(TsKind::Call)),
    Some(Kind::Ts(TsKind::Statement)),
];

/// The Python scopes code is found in, and the top level of the file.
const PY_CODE: &[Option<Kind>] = &[
    None,
    Some(Kind::Py(PyKind::Type)),
    Some(Kind::Py(PyKind::Function)),
    Some(Kind::Py(PyKind::Method)),
    Some(Kind::Py(PyKind::Condition)),
    Some(Kind::Py(PyKind::MainGuard)),
    Some(Kind::Py(PyKind::Statement)),
    Some(Kind::Py(PyKind::Call)),
    Some(Kind::Py(PyKind::Assignment)),
    Some(Kind::Py(PyKind::DictKey)),
    Some(Kind::Py(PyKind::Entry)),
];

impl Kind {
    /// The language of the files the kind can be declared for; one every
    /// language shares, resolved by the shared vocabulary, can be declared
    /// for any file.
    pub fn language(self) -> Option<Language> {
        match self {
            Kind::Cxx(_) => Some(Language::Cxx),
            Kind::Java(_) => Some(Language::Java),
            Kind::Ts(_) => Some(Language::TypeScript),
            Kind::Py(_) => Some(Language::Python),
            Kind::Gn(_) => Some(Language::Gn),
            Kind::Json5(_) => Some(Language::Json5),
            Kind::Text(_) | Kind::Token | Kind::Regex => None,
        }
    }

    /// Whether the kind is a C++ class-like declaration.
    pub fn is_type(self) -> bool {
        matches!(self, Kind::Cxx(kind) if kind.is_type())
    }

    /// The kinds a scope of the kind may be nested in, `None` being the top
    /// level of a file.
    pub fn parents(self) -> &'static [Option<Kind>] {
        const TYPES: &[Option<Kind>] = &[
            Some(Kind::Cxx(CxxKind::Type)),
            Some(Kind::Cxx(CxxKind::Struct)),
            Some(Kind::Cxx(CxxKind::Union)),
        ];
        const ANYWHERE: &[Option<Kind>] = &[
            None,
            Some(Kind::Cxx(CxxKind::Type)),
            Some(Kind::Cxx(CxxKind::Struct)),
            Some(Kind::Cxx(CxxKind::Union)),
            Some(Kind::Cxx(CxxKind::Method)),
            Some(Kind::Cxx(CxxKind::Section)),
            Some(Kind::Cxx(CxxKind::Function)),
            Some(Kind::Gn(GnKind::Target)),
            Some(Kind::Gn(GnKind::Template)),
            Some(Kind::Gn(GnKind::Condition)),
            Some(Kind::Ts(TsKind::Call)),
            Some(Kind::Ts(TsKind::Type)),
            Some(Kind::Ts(TsKind::Method)),
            Some(Kind::Ts(TsKind::Properties)),
            Some(Kind::Ts(TsKind::Interface)),
            Some(Kind::Ts(TsKind::Enum)),
            Some(Kind::Ts(TsKind::Variable)),
            Some(Kind::Ts(TsKind::Function)),
            Some(Kind::Ts(TsKind::ObjectKey)),
            Some(Kind::Ts(TsKind::Statement)),
            Some(Kind::Py(PyKind::Type)),
            Some(Kind::Py(PyKind::Function)),
            Some(Kind::Py(PyKind::Method)),
            Some(Kind::Py(PyKind::Assignment)),
            Some(Kind::Py(PyKind::Call)),
            Some(Kind::Py(PyKind::DictKey)),
            Some(Kind::Py(PyKind::Entry)),
            Some(Kind::Py(PyKind::Condition)),
            Some(Kind::Py(PyKind::MainGuard)),
            Some(Kind::Py(PyKind::Statement)),
            Some(Kind::Java(JavaKind::Type)),
            Some(Kind::Java(JavaKind::Method)),
            Some(Kind::Java(JavaKind::Constructor)),
            Some(Kind::Java(JavaKind::Field)),
            Some(Kind::Java(JavaKind::Enum)),
            Some(Kind::Java(JavaKind::IntDef)),
            Some(Kind::Java(JavaKind::Anonymous)),
            Some(Kind::Java(JavaKind::StaticBlock)),
            Some(Kind::Java(JavaKind::Condition)),
            Some(Kind::Java(JavaKind::Case)),
            Some(Kind::Java(JavaKind::Call)),
            Some(Kind::Java(JavaKind::Statement)),
            Some(Kind::Java(JavaKind::Initialiser)),
            Some(Kind::Java(JavaKind::Switch)),
            Some(Kind::Java(JavaKind::Annotation)),
            Some(Kind::Cxx(CxxKind::Namespace)),
            Some(Kind::Cxx(CxxKind::Statement)),
            Some(Kind::Cxx(CxxKind::Condition)),
            Some(Kind::Cxx(CxxKind::Call)),
            Some(Kind::Cxx(CxxKind::Construction)),
            Some(Kind::Cxx(CxxKind::Switch)),
            Some(Kind::Cxx(CxxKind::Case)),
            Some(Kind::Cxx(CxxKind::Initialiser)),
            Some(Kind::Cxx(CxxKind::Closure)),
            Some(Kind::Cxx(CxxKind::Field)),
            Some(Kind::Cxx(CxxKind::PpIf)),
            Some(Kind::Cxx(CxxKind::MacroList)),
            Some(Kind::Cxx(CxxKind::Metadata)),
            Some(Kind::Cxx(CxxKind::StaticAssert)),
            Some(Kind::Cxx(CxxKind::Constructor)),
            Some(Kind::Cxx(CxxKind::Destructor)),
            Some(Kind::Cxx(CxxKind::Else)),
            Some(Kind::Cxx(CxxKind::Loop)),
            Some(Kind::Text(TextKind::File)),
            Some(Kind::Text(TextKind::Line)),
            Some(Kind::Text(TextKind::Region)),
        ];
        match self {
            Kind::Cxx(CxxKind::Type | CxxKind::Struct | CxxKind::Union) => &[
                None,
                Some(Kind::Cxx(CxxKind::Namespace)),
                Some(Kind::Cxx(CxxKind::Type)),
                Some(Kind::Cxx(CxxKind::Struct)),
                Some(Kind::Cxx(CxxKind::Union)),
            ],
            Kind::Cxx(CxxKind::Function | CxxKind::Namespace) => {
                &[None, Some(Kind::Cxx(CxxKind::Namespace))]
            }
            Kind::Cxx(CxxKind::Feature) => {
                &[None, Some(Kind::Cxx(CxxKind::Namespace)), Some(Kind::Cxx(CxxKind::PpIf))]
            }
            Kind::Cxx(
                CxxKind::Name
                | CxxKind::Statement
                | CxxKind::Condition
                | CxxKind::Call
                | CxxKind::Construction
                | CxxKind::Switch
                | CxxKind::Initialiser
                | CxxKind::Closure
                | CxxKind::Else
                | CxxKind::Loop,
            ) => CXX_CODE,
            Kind::Cxx(CxxKind::Case) => &[Some(Kind::Cxx(CxxKind::Switch))],
            Kind::Cxx(CxxKind::Field) => TYPES,
            // Read from the text, so within any scope with a span.
            Kind::Cxx(CxxKind::PpIf | CxxKind::MacroList | CxxKind::Metadata) => {
                &[None, Some(Kind::Cxx(CxxKind::Namespace)), Some(Kind::Cxx(CxxKind::PpIf))]
            }
            Kind::Cxx(CxxKind::StaticAssert) => CXX_CODE,
            Kind::Cxx(CxxKind::Includes | CxxKind::Enum)
            | Kind::Py(PyKind::Override | PyKind::Imports | PyKind::Function | PyKind::MainGuard)
            | Kind::Ts(
                TsKind::Imports
                | TsKind::Type
                | TsKind::Interface
                | TsKind::Enum
                | TsKind::Function,
            )
            | Kind::Json5(Json5Kind::Entry | Json5Kind::List)
            | Kind::Java(JavaKind::Imports) => &[None],
            Kind::Py(PyKind::Type) => &[None, Some(Kind::Py(PyKind::Type))],
            Kind::Py(PyKind::Method) => &[Some(Kind::Py(PyKind::Type))],
            Kind::Py(
                PyKind::Assignment
                | PyKind::Call
                | PyKind::DictKey
                | PyKind::Entry
                | PyKind::Condition
                | PyKind::Statement,
            ) => PY_CODE,
            Kind::Ts(TsKind::Method | TsKind::Properties) => &[Some(Kind::Ts(TsKind::Type))],
            Kind::Ts(TsKind::Call | TsKind::Statement | TsKind::Variable) => TS_CODE,
            Kind::Ts(TsKind::ObjectKey) => &[
                None,
                Some(Kind::Ts(TsKind::Method)),
                Some(Kind::Ts(TsKind::Function)),
                Some(Kind::Ts(TsKind::Call)),
                Some(Kind::Ts(TsKind::Statement)),
                Some(Kind::Ts(TsKind::Variable)),
                Some(Kind::Ts(TsKind::Properties)),
                Some(Kind::Ts(TsKind::ObjectKey)),
            ],
            Kind::Java(JavaKind::Type | JavaKind::Enum | JavaKind::IntDef) => {
                &[None, Some(Kind::Java(JavaKind::Type)), Some(Kind::Java(JavaKind::Enum))]
            }
            Kind::Java(JavaKind::Method | JavaKind::Field) => &[
                Some(Kind::Java(JavaKind::Type)),
                Some(Kind::Java(JavaKind::Enum)),
                Some(Kind::Java(JavaKind::Anonymous)),
            ],
            Kind::Java(JavaKind::Constructor) => {
                &[Some(Kind::Java(JavaKind::Type)), Some(Kind::Java(JavaKind::Enum))]
            }
            Kind::Java(
                JavaKind::Anonymous
                | JavaKind::Construction
                | JavaKind::Call
                | JavaKind::Statement
                | JavaKind::Condition
                | JavaKind::Initialiser
                | JavaKind::Switch,
            ) => JAVA_CODE,
            Kind::Java(JavaKind::Case) => &[Some(Kind::Java(JavaKind::Switch))],
            Kind::Java(JavaKind::StaticBlock) => {
                &[Some(Kind::Java(JavaKind::Type)), Some(Kind::Java(JavaKind::Enum))]
            }
            Kind::Java(JavaKind::Annotation) => &[
                Some(Kind::Java(JavaKind::Type)),
                Some(Kind::Java(JavaKind::Enum)),
                Some(Kind::Java(JavaKind::IntDef)),
                Some(Kind::Java(JavaKind::Method)),
                Some(Kind::Java(JavaKind::Constructor)),
                Some(Kind::Java(JavaKind::Field)),
            ],
            Kind::Cxx(
                CxxKind::Method | CxxKind::Section | CxxKind::Constructor | CxxKind::Destructor,
            ) => TYPES,
            Kind::Gn(GnKind::Target) => &[None, Some(Kind::Gn(GnKind::Template))],
            Kind::Gn(GnKind::Template | GnKind::Imports | GnKind::Variable) => &[None],
            Kind::Gn(GnKind::Condition) => &[
                None,
                Some(Kind::Gn(GnKind::Target)),
                Some(Kind::Gn(GnKind::Template)),
                Some(Kind::Gn(GnKind::Condition)),
            ],
            Kind::Regex
            | Kind::Token
            | Kind::Text(TextKind::Anchor | TextKind::Line | TextKind::Region) => ANYWHERE,
            Kind::Text(TextKind::File) => &[None],
        }
    }

    /// The call declaring the kind, e.g. `cxx.function`.
    pub fn as_str(self) -> &'static str {
        match self {
            Kind::Cxx(kind) => kind.as_str(),
            Kind::Java(kind) => kind.as_str(),
            Kind::Ts(kind) => kind.as_str(),
            Kind::Py(kind) => kind.as_str(),
            Kind::Gn(kind) => kind.as_str(),
            Kind::Json5(kind) => kind.as_str(),
            Kind::Text(kind) => kind.as_str(),
            Kind::Token => "replace_token",
            Kind::Regex => "re.match",
        }
    }
}

/// A regular expression, as written.
#[derive(Clone, Debug, PartialEq, Allocative)]
pub struct Pattern {
    /// The regex, in the syntax of Rust's `regex` crate.
    pub source: String,
    /// Whether `.` matches line breaks.
    pub dotall: bool,
    /// Whether `^` and `$` match at each line.
    pub multiline: bool,
    /// Whether it needs `fancy-regex`, for lookaround or backreferences.
    pub fancy: bool,
}

/// A GN value as written in GN: `true`, `42`, `"text"`, or a list.
#[derive(Clone, Debug, PartialEq, Allocative)]
pub enum GnValue {
    /// A single value, as GN writes it.
    Scalar(String),
    /// A list's elements, each as GN writes it.
    List(Vec<String>),
}

/// A Java declaration's access.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Allocative)]
pub enum Visibility {
    /// `public`.
    Public,
    /// `protected`.
    Protected,
    /// `private`.
    Private,
    /// Package-private: no access keyword.
    Package,
}

impl Visibility {
    /// The access keyword, none for package-private.
    pub fn keyword(self) -> Option<&'static str> {
        match self {
            Visibility::Public => Some("public"),
            Visibility::Protected => Some("protected"),
            Visibility::Private => Some("private"),
            Visibility::Package => None,
        }
    }
}

/// A Java modifier, other than an access, in the order Java style writes
/// them.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Allocative)]
pub enum JavaModifier {
    /// `abstract`.
    Abstract,
    /// `static`.
    Static,
    /// `final`.
    Final,
    /// `transient`.
    Transient,
    /// `volatile`.
    Volatile,
    /// `synchronized`.
    Synchronized,
    /// `native`.
    Native,
    /// `strictfp`.
    Strictfp,
    /// `default`.
    Default,
    /// `sealed`.
    Sealed,
    /// `non-sealed`.
    NonSealed,
}

impl JavaModifier {
    /// The modifier as Java writes it.
    pub fn keyword(self) -> &'static str {
        match self {
            JavaModifier::Abstract => "abstract",
            JavaModifier::Static => "static",
            JavaModifier::Final => "final",
            JavaModifier::Transient => "transient",
            JavaModifier::Volatile => "volatile",
            JavaModifier::Synchronized => "synchronized",
            JavaModifier::Native => "native",
            JavaModifier::Strictfp => "strictfp",
            JavaModifier::Default => "default",
            JavaModifier::Sealed => "sealed",
            JavaModifier::NonSealed => "non-sealed",
        }
    }
}

/// A guard code is surrounded with.
#[derive(Clone, Debug, PartialEq, Allocative)]
pub enum Guard {
    /// `#if condition` ... `#endif`.
    Preprocessor(String),
    /// GN's `if (condition) { ... }`.
    Gn(String),
}

/// How many times a node must match.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Allocative)]
pub enum Expect {
    /// Exactly this many times.
    Exactly(u32),
    /// At least once.
    AtLeastOne,
}

impl Expect {
    /// Whether matching `count` times is as many as expected.
    pub fn admits(self, count: usize) -> bool {
        match self {
            Expect::Exactly(n) => count == n as usize,
            Expect::AtLeastOne => count > 0,
        }
    }
}

/// An action every language shares, planned from its scope's binding once
/// each language has bound its scopes.
#[derive(Clone, Debug, PartialEq, Allocative)]
pub enum Shared {
    /// Removes the scope's span: its lines, with the comment lines directly
    /// above them, when it has them to itself.
    Delete,
    /// Renames the declaration, and each whole token of its name in the
    /// file, outside strings and comments.
    RenameTo(String),
    /// Replaces a token, `Kind::Token`'s, with this one.
    ReplaceToken(String),
    /// Inserts code before each `return` of a body.
    BeforeReturn(Code),
    /// Keeps the scope's lines but leaves them out of the build.
    Disable,
    /// Surrounds the scope's lines with a guard.
    Guard(Guard),
    /// Inserts an argument at `position` in a call's, from 0.
    InsertArgument {
        /// The argument, as written.
        argument: String,
        /// Its position among the arguments, from 0.
        position: usize,
    },
}

/// An action on the statement a scope is, or is in: code beside it, or in
/// its place.
#[derive(Clone, Debug, PartialEq, Allocative)]
pub enum Statement {
    /// Inserts statements before it.
    InsertBefore(Code),
    /// Inserts statements after it.
    InsertAfter(Code),
    /// Replaces it.
    Replace(Code),
    /// Removes it, and the line break ending its line.
    Remove,
}

/// An action on the elements of a list a scope holds, which it names by
/// their text, blanks aside.
#[derive(Clone, Debug, PartialEq, Allocative)]
pub enum Elements {
    /// Inserts elements at its start, ahead of the comments opening it, in
    /// order.
    Prepend(Vec<String>),
    /// Inserts elements at its end, in order.
    Append(Vec<String>),
    /// Removes elements.
    Remove(Vec<String>),
    /// Replaces elements where they are.
    Replace(Vec<(String, String)>),
}

/// What a scope does to the code it matches.
#[derive(Clone, Debug, PartialEq, Allocative)]
pub enum Action {
    /// Renames a type, and every token of its name in the file.
    Rename(String),
    /// Befriends a class or function, as `friend` declares it.
    Friend(String),
    /// Drops `final` from a class head, so the class can be subclassed.
    DropFinal,
    /// Befriends a gtest test: `FRIEND_TEST_ALL_PREFIXES(suite, name)`.
    FriendTest {
        /// The test suite.
        suite: String,
        /// The test's name.
        name: String,
    },
    /// Drops `const` from a method or a field.
    DropConst,
    /// Replaces base classes of a type, by name.
    ChangeBase(Vec<(String, String)>),
    /// Replaces a call with `format`, the call in place of its `{}`.
    Wrap(String),
    /// Makes each of `expect` overloads virtual.
    MakeVirtual {
        /// How many overloads it changes.
        expect: Expect,
    },
    /// Inserts code at the start of a scope: a function's first statements,
    /// a section's first members.
    Prepend(Code),
    /// Inserts code at the end of a scope: a section's last members. Each
    /// block is placed as if appended on its own.
    Append(Vec<Code>),
    /// Overrides a feature's default state, in each of `expect` definitions.
    SetDefault {
        /// The default state, e.g. `base::FEATURE_DISABLED_BY_DEFAULT`.
        value: String,
        /// How many definitions it overrides.
        expect: Expect,
    },
    /// Includes each header where clang-format sorts it, in turn.
    AddIncludes(Vec<String>),
    /// Inserts code after a source's leading directives, e.g. forward
    /// declarations.
    AfterIncludes(Code),
    /// Appends enum entries after the last one, or before `last`, which is
    /// re-pointed at the last new entry if it carries a value.
    AddEntries {
        /// The entries, as written.
        entries: Vec<String>,
        /// The sentinel kept last, if any.
        last: Option<String>,
    },
    /// Adds `value` to a GN list: appended after its assignment, or as a
    /// new assignment if the scope has none.
    AddToList {
        /// The list's name.
        list: String,
        /// The value, as GN writes it.
        value: String,
    },
    /// Appends `value` to a GN list at the end of the target's body, for a
    /// list defined elsewhere, e.g. by `set_defaults`.
    ExtendList {
        /// The list's name.
        list: String,
        /// The value, as GN writes it.
        value: String,
    },
    /// Imports a `.gni` at the top of the file.
    Import(String),
    /// Removes `value` from a GN list variable: `list -= value`.
    SubtractFromList {
        /// The list variable's name.
        list: String,
        /// The value, as GN writes it.
        value: String,
    },
    /// Appends GN code at the end of a target's body.
    AppendCode(Code),
    /// Inserts `value` into a GN target's list literal where `gn format`
    /// sorts it, or as a new assignment where the style guide orders it.
    InsertIntoList {
        /// The list's name.
        list: String,
        /// The value, as GN writes it.
        value: String,
    },
    /// Sets a GN target's attribute, a GN expression or, with `list`, a list
    /// of those.
    SetAttribute {
        /// The attribute's name.
        name: String,
        /// Its value.
        value: GnValue,
    },
    /// Removes a GN target's assignments of an attribute.
    RemoveAttribute(String),
    /// Inserts code ahead of a function's body wrapped by `Then`, so an early
    /// return in it skips the `Then` code.
    Before(Code),
    /// Wraps a function's body in a lambda and runs `code` after it, with
    /// the body's value in `result_var` if given. `return_type` overrides
    /// the lambda's, which is otherwise the function's.
    Then {
        /// The code run after the body.
        code: Code,
        /// The variable holding the body's value, if the code reads it.
        result_var: Option<String>,
        /// The lambda's return type, if not the function's.
        return_type: Option<String>,
    },
    /// Loads Brave's override of a Python file: its `chromium_src`
    /// counterpart, or the file given.
    InlineOverride(Option<String>),
    /// Inserts import statements above a TypeScript file's first statement,
    /// in order.
    AddImports(Vec<String>),
    /// Adds names to the named imports from each module, or imports them
    /// from it.
    AddNamedImports(Vec<(String, Vec<String>)>),
    /// Adds members to a type: after the member named `after`, or at its
    /// end.
    AddMembers {
        /// The members, written in full.
        members: Vec<Code>,
        /// The member they go after, or the end if none.
        after: Option<String>,
    },
    /// Inserts elements after the scope's own, in its list.
    InsertElementsAfter(Vec<String>),
    /// Decorates a Python function or class, nearest its `def`.
    AddDecorator(String),
    /// Declares a GN target with another call, e.g. `component`.
    Retype(String),
    /// Moves a function, with the comments above it, out of its namespace,
    /// to just after it.
    MoveOut,
    /// One every language shares.
    Shared(Shared),
    /// One on the statement the scope is, or is in.
    Statement(Statement),
    /// One on the elements of the list the scope holds.
    Elements(Elements),
    /// Inserts code on lines before or after the anchor's line.
    AnchorCode {
        /// The anchor, as a pattern.
        pattern: Pattern,
        /// The code.
        code: Code,
        /// Whether it goes after the anchor's line, rather than before.
        after: bool,
    },
    /// Removes imports, by the name each imports.
    RemoveImports(Vec<String>),
    /// Sets a Java declaration's access: `public`, `protected`, `private`,
    /// or `package` for none.
    SetVisibility(Visibility),
    /// Adds modifiers, e.g. `abstract`, where Java orders them.
    AddModifiers(Vec<JavaModifier>),
    /// Drops modifiers, e.g. `final`.
    DropModifiers(Vec<JavaModifier>),
    /// Sets the class a Java class extends.
    SetExtends(String),
    /// Adds interfaces a Java class implements.
    AddImplements(Vec<String>),
    /// Sets the value a field is initialised with.
    SetValue(String),
    /// Adds an annotation to a declaration.
    AddAnnotation(String),
    /// Removes an annotation from a declaration, by its name.
    RemoveAnnotation(String),
    /// Adds an argument at the end of a call's.
    AddArgument(String),
    /// Calls another method instead, with the call's arguments.
    ReplaceCallee(String),
    /// Extends a condition with `|| expr`.
    AddOr(String),
    /// Extends a condition with `&& expr`.
    AddAnd(String),
    /// Moves a construct to the end of its file.
    MoveToEnd,
    /// Sets a preprocessor condition, in each of `expect` branches.
    SetCondition {
        /// The condition.
        value: String,
        /// How many branches it sets.
        expect: Expect,
    },
    /// Adds `by` to the integer a `static_assert` compares, as `N + by`.
    Adjust(i64),
    /// Adds captures to a lambda's capture list.
    AddCapture(Vec<String>),
    /// Adds labels to a case, sharing its body.
    AddLabels(Vec<String>),
    /// Adds cases, as code, at the top of a switch.
    AddCases(Vec<Code>),
    /// Renames a method to `name`, optionally with another `visibility`,
    /// and puts a method with its signature and `wrapper` as body in its
    /// place.
    RenameToImpl {
        /// The original's name.
        name: String,
        /// The body of the function taking the original's place.
        wrapper: Code,
        /// The renamed function's access, if not the original's.
        visibility: Option<Visibility>,
    },
    /// Replaces the type constructed at each of `expect` sites, or with
    /// `factory`, the whole of `std::make_unique<T>` and its kin.
    ReplaceConstruction {
        /// The type or factory function in its place.
        with: String,
        /// How many sites it replaces.
        expect: Expect,
        /// Whether `with` is a factory replacing `std::make_unique<T>` whole.
        factory: bool,
    },
    /// Sets a field an object has to a JSON5 value, as written.
    SetField {
        /// The field's name.
        name: String,
        /// The value, as JSON5 writes it.
        value: String,
    },
    /// Sets a Blink runtime feature's `base_feature_status`, `enabled` or
    /// `disabled`, and marks it `brave_base_feature_overridden`.
    SetRuntimeFeatureState(String),
    /// Replaces each match, with `$name` and `${1}` expanded.
    Regex {
        /// The regex.
        pattern: Pattern,
        /// Its replacement, with `$name` and `${1}` expanded.
        replace: String,
        /// How many times it matches.
        expect: Expect,
    },
}

/// What tells a scope apart from others of its name.
#[derive(Clone, Debug, PartialEq, Eq, Hash, Allocative)]
pub enum Qualifier {
    /// An overload's parameter types, in order: `int, const Foo&`.
    Parameters(String),
    /// An argument a call, or an anonymous class's construction, is given,
    /// blanks collapsed.
    Argument(String),
    /// An element of the value an assignment assigns, blanks collapsed.
    Element(String),
    /// An entry an anonymous enum holds.
    Entry(String),
    /// The key whose value names a dict among a list's.
    Key(String),
    /// The text a region's last line holds.
    End(String),
    /// The call declaring a GN target, e.g. `source_set`.
    TargetType(String),
    /// A GN variable an import supplies, rather than one the file assigns.
    Imported,
}

impl fmt::Display for Qualifier {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Qualifier::Parameters(text)
            | Qualifier::Argument(text)
            | Qualifier::Element(text)
            | Qualifier::Entry(text)
            | Qualifier::Key(text)
            | Qualifier::End(text)
            | Qualifier::TargetType(text) => f.write_str(text),
            Qualifier::Imported => f.write_str("imported"),
        }
    }
}

/// A scope and what to do in it.
#[derive(Clone, Debug, Allocative)]
pub struct Decl {
    /// What it matches.
    pub kind: Kind,
    /// What it matches it by, e.g. a function's name.
    pub name: String,
    /// What it does, in order.
    pub actions: Vec<Action>,
    /// The scopes nested in it.
    pub children: Vec<Decl>,
    /// What tells the scope apart from others of its name, e.g. the call
    /// declaring a GN target.
    pub qualifier: Option<Qualifier>,
    /// Which of the scope's matches within its parent it is, from 1, when
    /// it has several.
    pub nth: Option<u32>,
    /// Where the declaring call is.
    pub origin: Origin,
    /// What the call does and why: the comment directly above it.
    pub description: Option<String>,
}

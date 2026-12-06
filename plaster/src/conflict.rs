// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! What upstream can hold that keeps an action from applying to the scope it
//! matched. Resolving records conflicts on the graph rather than failing, and
//! the check reports each after the scope, as in
//! `foo.h.star:3:5: cxx.type("Foo"): the class is not final`.

use std::fmt;

/// What keeps an action from applying, as found in upstream.
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Conflict {
    // Where an action's code goes.
    /// The scope shares its lines with other code, which a line-wise action
    /// would take along.
    SharesLines,
    /// The scope is not within a statement for code to go around.
    NotInStatement,
    /// The scope has no body to hold code.
    NoBody,
    /// A Python scope has no indented block to hold code.
    NoBlock,
    /// A guard was given for a language other than the file's.
    GuardsOnly {
        /// The guard's function, e.g. `preprocessor_if`.
        guard: &'static str,
        /// The language it guards.
        language: &'static str,
    },

    // Calls and returns.
    /// The scope does not end in a call's argument list.
    NoArgumentList,
    /// The call has fewer arguments than an argument's position needs.
    TooFewArguments {
        /// How many arguments the call has.
        count: usize,
        /// Where the inserted argument goes.
        position: usize,
    },
    /// The file's language has no returns to find.
    NoReturnsToFind,
    /// The body has no `return`.
    NoReturn,
    /// A `return` shares its line, so code cannot go on a line before it.
    ReturnSharesLine,
    /// An `if` or `else` holds a `return` without braces, whose place a line
    /// inserted before it would take.
    ReturnWithoutBraces,
    /// The block has no braces for code to go inside.
    NoBraces,
    /// A construction uses `new`, which no factory call replaces.
    ConstructsWithNew,

    // Lists, enums and members.
    /// The list has no element of the name.
    NoElement(String),
    /// The list has no entries.
    NoEntries,
    /// The enum has no entries to add after.
    EnumHasNoEntries,
    /// The Java enum or interface has no constants.
    NoConstants,
    /// The Java type has no constants or no `@IntDef` list to add to.
    NoConstantsOrIntDef,
    /// The TypeScript variable is initialised with neither an array nor an
    /// object.
    NotArrayOrObject,
    /// The Python value is not a list, tuple, set or dict.
    NotCollection,
    /// The type has no member of the name.
    NoMember(String),
    /// The type has several members of the name.
    MembersNamed {
        /// How many members have it.
        count: usize,
        /// The name.
        name: String,
    },
    /// The JSON5 entry has no field of the name.
    EntryLacks(String),
    /// The JSON5 entry has no field to place a feature's state by.
    NoFieldForState,

    // Switches.
    /// The switch has no cases to add to.
    NoCases,
    /// An `add_case` block holds code outside its cases.
    CodeOutsideCases,
    /// The switch already has a case of the label.
    AlreadyHasCase(String),
    /// The Java switch writes its cases in the other style.
    CaseStyle {
        /// Whether the switch's cases are arrow cases, `case X ->`.
        arrow: bool,
    },
    /// An `add_case` block ends in labels that fall through to nothing.
    LabelsWithoutStatements,
    /// The case is an arrow case, with no statements to prepend to.
    ArrowCase,

    // C++ classes and methods.
    /// The class has no base classes.
    NoBaseClasses,
    /// The class does not derive from the base.
    DoesNotDerive(String),
    /// The scope is not in a namespace to move out of.
    NotInNamespace,
    /// The condition compares no integer to adjust.
    NoIntegerCompared,
    /// The enum ends in another entry than its sentinel.
    EnumEndsIn {
        /// The entry it ends in.
        last: String,
        /// The sentinel expected last.
        sentinel: String,
    },
    /// The method is not `const`.
    NotConst,
    /// The class is not `final`.
    NotFinal,

    // Java modifiers and annotations.
    /// The declaration already has the visibility or modifier.
    AlreadyIs(String),
    /// The declaration is already package-private.
    AlreadyPackagePrivate,
    /// The declaration lacks the modifier.
    IsNot(String),
    /// The declaration already carries the annotation.
    AlreadyAnnotated(String),
    /// The declaration does not carry the annotation.
    NotAnnotated(String),

    // Includes and imports.
    /// The header is already included.
    AlreadyIncluded(String),
    /// The file opens with code, so a header has nowhere to go.
    NowhereToInclude(String),
    /// The file opens with no directive to insert code after.
    NoDirectiveToInsertAfter,
    /// The import is already there.
    AlreadyImported(String),
    /// The name is already imported from the module.
    AlreadyImportedFrom {
        /// The name imported.
        name: String,
        /// The module it is imported from.
        module: String,
    },
    /// The import is not there to remove.
    NotImported(String),
    /// The file has no statement for an import to go above.
    NoStatementToImportAbove,
    /// The Java file has no package or imports for an import to go after.
    NoPackageOrImports,
    /// The Python file already loads its override.
    AlreadyLoadsOverride,

    // GN targets.
    /// The target is not declared exactly once.
    TargetNotDeclaredOnce,
    /// The target's declaring call is not found.
    DeclaringCallNotFound,
    /// The list is assigned something other than a list literal.
    NotListLiteral(String),
    /// The value is already in the list.
    AlreadyInList {
        /// The value, as GN spells it.
        value: String,
        /// The list.
        list: String,
    },
    /// The variable is already set to the value.
    AlreadySet {
        /// The variable.
        name: String,
        /// Its value, as GN spells it.
        value: String,
    },
    /// The list is only assigned in a conditional, where values belong in
    /// `gn.condition`.
    AssignedInConditional(String),
    /// The list is only assigned in a conditional, which `gn edit` would
    /// rewrite.
    AssignedInConditionalForGnEdit(String),
    /// The variable is also assigned in a conditional, which `gn edit`
    /// leaves for manual review.
    AlsoAssignedInConditional(String),
    /// The target has neither the condition nor an assignment of the list
    /// to add one after.
    NoConditionOrAssignment {
        /// The condition.
        condition: String,
        /// The list.
        list: String,
    },
}

impl fmt::Display for Conflict {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Conflict::SharesLines => write!(f, "shares its lines with other code"),
            Conflict::NotInStatement => write!(f, "is not in a statement"),
            Conflict::NoBody => write!(f, "has no body"),
            Conflict::NoBlock => write!(f, "has no block"),
            Conflict::GuardsOnly { guard, language } => {
                write!(f, "`{guard}` guards {language} only")
            }
            Conflict::NoArgumentList => write!(f, "ends in no argument list"),
            Conflict::TooFewArguments { count, position } => {
                write!(f, "has {count} arguments, too few for one at {position}")
            }
            Conflict::NoReturnsToFind => write!(f, "has no returns plaster can find"),
            Conflict::NoReturn => write!(f, "has no `return`"),
            Conflict::ReturnSharesLine => {
                write!(f, "has a `return` sharing its line, which code cannot go before")
            }
            Conflict::ReturnWithoutBraces => {
                write!(f, "has a `return` an `if` or `else` holds without braces")
            }
            Conflict::NoBraces => write!(f, "has no braces to prepend to"),
            Conflict::ConstructsWithNew => {
                write!(f, "constructs with `new`, which no factory call replaces")
            }
            Conflict::NoElement(name) => write!(f, "has no element `{name}`"),
            Conflict::NoEntries => write!(f, "has no entries"),
            Conflict::EnumHasNoEntries => write!(f, "the enum has no entries"),
            Conflict::NoConstants => write!(f, "has no constants"),
            Conflict::NoConstantsOrIntDef => write!(f, "has no constants or no `@IntDef` list"),
            Conflict::NotArrayOrObject => {
                write!(f, "is not initialised with an array or an object")
            }
            Conflict::NotCollection => write!(f, "is not a list, tuple, set or dict"),
            Conflict::NoMember(name) => write!(f, "has no member `{name}`"),
            Conflict::MembersNamed { count, name } => write!(f, "has {count} members named `{name}`"),
            Conflict::EntryLacks(name) => write!(f, "the entry has no `{name}`"),
            Conflict::NoFieldForState => write!(f, "the entry has no field to place the state by"),
            Conflict::NoCases => write!(f, "has no cases to add to"),
            Conflict::CodeOutsideCases => write!(f, "`add_case` holds code outside cases"),
            Conflict::AlreadyHasCase(label) => write!(f, "already has a case `{label}`"),
            Conflict::CaseStyle { arrow } => {
                let style = if *arrow { "`case X ->`" } else { "`case X:`" };
                write!(f, "is written with {style} cases, as `add_case` must be")
            }
            Conflict::LabelsWithoutStatements => {
                write!(f, "`add_case` ends in labels without statements")
            }
            Conflict::ArrowCase => {
                write!(f, "is an arrow case, with no statements to prepend to")
            }
            Conflict::NoBaseClasses => write!(f, "has no base classes"),
            Conflict::DoesNotDerive(base) => write!(f, "does not derive from `{base}`"),
            Conflict::NotInNamespace => write!(f, "is not in a namespace to move out of"),
            Conflict::NoIntegerCompared => write!(f, "compares no integer to adjust"),
            Conflict::EnumEndsIn { last, sentinel } => {
                write!(f, "the enum ends in `{last}`, not in `{sentinel}`")
            }
            Conflict::NotConst => write!(f, "is not const"),
            Conflict::NotFinal => write!(f, "the class is not final"),
            Conflict::AlreadyIs(modifier) => write!(f, "is already {modifier}"),
            Conflict::AlreadyPackagePrivate => write!(f, "is already package-private"),
            Conflict::IsNot(modifier) => write!(f, "is not {modifier}"),
            Conflict::AlreadyAnnotated(name) => write!(f, "is already annotated `@{name}`"),
            Conflict::NotAnnotated(name) => write!(f, "is not annotated `@{name}`"),
            Conflict::AlreadyIncluded(header) => write!(f, "{header} is already included"),
            Conflict::NowhereToInclude(header) => {
                write!(f, "there is nowhere to include {header}: the file opens with code")
            }
            Conflict::NoDirectiveToInsertAfter => {
                write!(f, "the file opens with no directive to insert after")
            }
            Conflict::AlreadyImported(import) => write!(f, "`{import}` is already imported"),
            Conflict::AlreadyImportedFrom { name, module } => {
                write!(f, "`{name}` is already imported from `{module}`")
            }
            Conflict::NotImported(import) => write!(f, "`{import}` is not imported"),
            Conflict::NoStatementToImportAbove => {
                write!(f, "the file has no statement to import above")
            }
            Conflict::NoPackageOrImports => {
                write!(f, "the file has no package or imports to add after")
            }
            Conflict::AlreadyLoadsOverride => write!(f, "the file already loads its override"),
            Conflict::TargetNotDeclaredOnce => write!(f, "the target is not declared once"),
            Conflict::DeclaringCallNotFound => write!(f, "its declaring call is not found"),
            Conflict::NotListLiteral(list) => write!(f, "`{list}` is not assigned a list literal"),
            Conflict::AlreadyInList { value, list } => write!(f, "{value} is already in `{list}`"),
            Conflict::AlreadySet { name, value } => write!(f, "`{name}` is already set to {value}"),
            Conflict::AssignedInConditional(list) => write!(
                f,
                "`{list}` is only assigned inside a conditional in the target; add it there with gn.condition"
            ),
            Conflict::AssignedInConditionalForGnEdit(list) => write!(
                f,
                "`{list}` is only assigned inside a conditional in the target, which gn edit would rewrite"
            ),
            Conflict::AlsoAssignedInConditional(name) => write!(
                f,
                "`{name}` is also assigned inside a conditional, which gn edit leaves for manual review"
            ),
            Conflict::NoConditionOrAssignment { condition, list } => write!(
                f,
                "the target has no `if ({condition})`, nor an assignment of `{list}` to add one after"
            ),
        }
    }
}

// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! The values plaster's helpers return for scopes to take: compiled regexes,
//! guards, and the constants a plaster names a closed set's value by, such as
//! `cxx.PROTECTED`.

use std::fmt;

use allocative::Allocative;
use anyhow::Result;
use starlark::any::ProvidesStaticType;
use starlark::starlark_simple_value;
use starlark::values::{starlark_value, NoSerialize, StarlarkValue};

use crate::decl::{JavaModifier, Pattern, Visibility};

/// Declares `$value`, the Starlark type of the constants a plaster names
/// `$enum`'s values by, each as `$namespace.$name`: so a scope taking one
/// rejects any other value where it is called.
macro_rules! constant_type {
    ($value:ident($enum:ty), $type:literal, $namespace:literal, { $($variant:ident => $name:literal),+ $(,)? }) => {
        #[doc = concat!("A `", $type, "` constant, as a plaster names it.")]
        #[derive(Debug, ProvidesStaticType, NoSerialize, Allocative)]
        pub(super) struct $value(pub(super) $enum);

        starlark_simple_value!($value);

        #[starlark_value(type = $type)]
        impl<'v> StarlarkValue<'v> for $value {}

        impl fmt::Display for $value {
            fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
                let name = match self.0 {
                    $(<$enum>::$variant => $name,)+
                };
                write!(f, "{}.{name}", $namespace)
            }
        }
    };
}

/// An action on a whole scope that takes no value, passed among the scopes
/// nested in it.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Allocative)]
pub(super) enum Verb {
    /// `remove()`: removes the scope.
    Remove,
    /// `disable()`: keeps the scope's lines out of the build.
    Disable,
}

/// A verb, as `remove()` or `disable()` returns it.
#[derive(Debug, ProvidesStaticType, NoSerialize, Allocative)]
pub(super) struct VerbValue(pub(super) Verb);

starlark_simple_value!(VerbValue);

#[starlark_value(type = "verb")]
impl<'v> StarlarkValue<'v> for VerbValue {}

impl fmt::Display for VerbValue {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self.0 {
            Verb::Remove => f.write_str("remove()"),
            Verb::Disable => f.write_str("disable()"),
        }
    }
}

/// The anonymous namespace, as `cxx.ANONYMOUS` names it to `cxx.namespace`.
#[derive(Debug, ProvidesStaticType, NoSerialize, Allocative)]
pub(super) struct AnonymousValue;

starlark_simple_value!(AnonymousValue);

#[starlark_value(type = "cxx.Anonymous")]
impl<'v> StarlarkValue<'v> for AnonymousValue {}

impl fmt::Display for AnonymousValue {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("cxx.ANONYMOUS")
    }
}

/// A C++ modifier a scope can add or drop.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Allocative)]
pub(super) enum CxxModifier {
    /// `virtual`, on a method or destructor.
    Virtual,
    /// `final`, on a class head.
    Final,
    /// `const`, on a method or data member.
    Const,
}

constant_type!(CxxModifierValue(CxxModifier), "cxx.Modifier", "cxx", {
    Virtual => "VIRTUAL",
    Final => "FINAL",
    Const => "CONST",
});

constant_type!(JavaModifierValue(JavaModifier), "java.Modifier", "java", {
    Abstract => "ABSTRACT",
    Static => "STATIC",
    Final => "FINAL",
    Transient => "TRANSIENT",
    Volatile => "VOLATILE",
    Synchronized => "SYNCHRONIZED",
    Native => "NATIVE",
    Strictfp => "STRICTFP",
    Default => "DEFAULT",
    Sealed => "SEALED",
    NonSealed => "NON_SEALED",
});

/// Where a C++ scope moves to.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Allocative)]
pub(super) enum Destination {
    /// Out of its namespace, to just after it.
    AfterNamespace,
    /// The end of the file.
    EndOfFile,
}

constant_type!(DestinationValue(Destination), "cxx.Destination", "cxx", {
    AfterNamespace => "AFTER_NAMESPACE",
    EndOfFile => "END_OF_FILE",
});

/// A C++ class's access level, as `cxx.section` names its sections.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Allocative)]
pub(super) enum Access {
    /// `public:`.
    Public,
    /// `protected:`.
    Protected,
    /// `private:`.
    Private,
}

impl Access {
    /// The access specifier's keyword.
    pub(super) fn keyword(self) -> &'static str {
        match self {
            Access::Public => "public",
            Access::Protected => "protected",
            Access::Private => "private",
        }
    }
}

constant_type!(AccessValue(Access), "cxx.Access", "cxx", {
    Public => "PUBLIC",
    Protected => "PROTECTED",
    Private => "PRIVATE",
});

/// A `base::Feature`'s default state.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Allocative)]
pub(super) enum FeatureDefault {
    /// `base::FEATURE_ENABLED_BY_DEFAULT`.
    Enabled,
    /// `base::FEATURE_DISABLED_BY_DEFAULT`.
    Disabled,
}

impl FeatureDefault {
    /// The state as C++ writes it.
    pub(super) fn code(self) -> &'static str {
        match self {
            FeatureDefault::Enabled => "base::FEATURE_ENABLED_BY_DEFAULT",
            FeatureDefault::Disabled => "base::FEATURE_DISABLED_BY_DEFAULT",
        }
    }
}

constant_type!(FeatureDefaultValue(FeatureDefault), "cxx.FeatureDefault", "cxx", {
    Enabled => "ENABLED_BY_DEFAULT",
    Disabled => "DISABLED_BY_DEFAULT",
});

constant_type!(VisibilityValue(Visibility), "java.Visibility", "java", {
    Public => "PUBLIC",
    Protected => "PROTECTED",
    Private => "PRIVATE",
    Package => "PACKAGE",
});

/// The state a Blink runtime feature is forced to.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Allocative)]
pub(super) enum RuntimeState {
    /// Enabled.
    Enabled,
    /// Disabled.
    Disabled,
}

impl RuntimeState {
    /// The state as `runtime_enabled_features.json5` writes it.
    pub(super) fn status(self) -> &'static str {
        match self {
            RuntimeState::Enabled => "enabled",
            RuntimeState::Disabled => "disabled",
        }
    }
}

constant_type!(RuntimeStateValue(RuntimeState), "json5.RuntimeState", "json5", {
    Enabled => "ENABLED",
    Disabled => "DISABLED",
});

/// A regex, as `re.pattern` or `re.literal` returns it: compiled once, when
/// the plaster file is evaluated, so an invalid one fails with a location.
#[derive(Debug, ProvidesStaticType, NoSerialize, Allocative)]
pub(super) struct PatternValue(pub(super) Pattern);

impl fmt::Display for PatternValue {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "re.pattern({:?})", self.0.source)
    }
}

starlark_simple_value!(PatternValue);

#[starlark_value(type = "re.pattern")]
impl<'v> StarlarkValue<'v> for PatternValue {}

/// A guard, as `preprocessor_if` or `gn_if` returns it, for `wrap`.
#[derive(Debug, ProvidesStaticType, NoSerialize, Allocative)]
pub(super) struct GuardValue(pub(super) crate::decl::Guard);

impl fmt::Display for GuardValue {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match &self.0 {
            crate::decl::Guard::Preprocessor(c) => write!(f, "preprocessor_if({c:?})"),
            crate::decl::Guard::Gn(c) => write!(f, "gn_if({c:?})"),
        }
    }
}

starlark_simple_value!(GuardValue);

#[starlark_value(type = "guard")]
impl<'v> StarlarkValue<'v> for GuardValue {}

pub(super) fn checked(pattern: Pattern) -> Result<PatternValue> {
    crate::text::compile(&pattern)?;
    Ok(PatternValue(pattern))
}

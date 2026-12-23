// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

//! Byte spans of upstream text: what scopes bind, what edits replace.

use std::fmt;
use std::ops::{Index, Range};

/// A half-open span of bytes, `start..end`, of a file's text.
#[derive(Clone, Copy, PartialEq, Eq, Hash, PartialOrd, Ord, Default)]
pub struct Span {
    /// The first byte.
    pub start: usize,
    /// The byte past the last.
    pub end: usize,
}

impl Span {
    /// The span from `start` to `end`.
    pub fn new(start: usize, end: usize) -> Span {
        debug_assert!(start <= end, "a span starts before it ends: {start}..{end}");
        Span { start, end }
    }

    /// The span of the first `len` bytes, as of a whole text that long.
    pub fn up_to(len: usize) -> Span {
        Span { start: 0, end: len }
    }

    /// The empty span at `offset`, where an insertion goes.
    pub fn empty(offset: usize) -> Span {
        Span { start: offset, end: offset }
    }

    /// How many bytes it spans.
    pub fn len(self) -> usize {
        self.end - self.start
    }

    /// Whether it spans no bytes.
    pub fn is_empty(self) -> bool {
        self.start == self.end
    }

    /// Whether `other` lies within it, ends included.
    pub fn contains(self, other: Span) -> bool {
        self.start <= other.start && other.end <= self.end
    }

    /// Whether each starts before the other ends: they share a byte, or one
    /// is empty and strictly inside the other, as an insertion into a span
    /// replaced.
    pub fn overlaps(self, other: Span) -> bool {
        self.start < other.end && other.start < self.end
    }

    /// Its bytes but the first and the last: what a pair of brackets holds.
    pub fn inside(self) -> Span {
        Span::new(self.start + 1, self.end - 1)
    }

    /// The span moved `by` bytes later.
    pub fn shifted(self, by: usize) -> Span {
        Span { start: self.start + by, end: self.end + by }
    }

    /// The span as an offset into `outer`, which holds it.
    pub fn relative_to(self, outer: Span) -> Span {
        debug_assert!(outer.contains(self), "{self:?} lies outside {outer:?}");
        Span { start: self.start - outer.start, end: self.end - outer.start }
    }

    /// The span as a `Range`, to slice with.
    pub fn range(self) -> Range<usize> {
        self.start..self.end
    }
}

impl fmt::Debug for Span {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "{}..{}", self.start, self.end)
    }
}

impl From<Range<usize>> for Span {
    fn from(range: Range<usize>) -> Span {
        Span::new(range.start, range.end)
    }
}

impl Index<Span> for str {
    type Output = str;

    fn index(&self, span: Span) -> &str {
        &self[span.range()]
    }
}

impl Index<Span> for String {
    type Output = str;

    fn index(&self, span: Span) -> &str {
        &self[span.range()]
    }
}

#[cfg(test)]
mod tests {
    use super::Span;

    #[test]
    fn containment_includes_the_ends() {
        let outer = Span::new(2, 8);
        assert!(outer.contains(Span::new(2, 8)));
        assert!(outer.contains(Span::empty(8)));
        assert!(!outer.contains(Span::new(1, 4)));
    }

    #[test]
    fn overlapping_spans_start_before_each_other_ends() {
        let span = Span::new(2, 8);
        assert!(span.overlaps(Span::new(7, 9)));
        assert!(span.overlaps(Span::empty(4)));
        assert!(!span.overlaps(Span::new(8, 9)));
        assert!(!span.overlaps(Span::empty(8)));
        assert!(!Span::empty(4).overlaps(Span::empty(4)));
    }

    #[test]
    fn spans_index_text() {
        assert_eq!(&"plaster"[Span::new(1, 4)], "las");
        assert_eq!(Span::new(3, 5).relative_to(Span::new(2, 9)), Span::new(1, 3));
        assert_eq!(Span::new(1, 3).shifted(2), Span::new(3, 5));
        assert_eq!(&"f(a, b)"[Span::new(1, 7).inside()], "a, b");
    }
}

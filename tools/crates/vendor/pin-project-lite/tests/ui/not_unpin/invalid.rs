// SPDX-License-Identifier: Apache-2.0 OR MIT

use pin_project_lite::pin_project;

pin_project! {
    #[project(!Send)] //~ ERROR no rules expected identifier `Send`
    struct Foo {
        field: u8,
    }
}

fn main() {}

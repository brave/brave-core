// SPDX-License-Identifier: Apache-2.0 OR MIT

use pin_project_lite::pin_project;

pin_project! { //~ ERROR no rules expected identifier `StructProjReplace`
    #[project_replace = StructProjReplace]
    struct Struct<T> {
        #[pin]
        field: T,
    }

    impl<T> PinnedDrop for Struct<T> {
        fn drop(_this: Pin<&mut Self>) {}
    }
}

pin_project! { //~ ERROR no rules expected identifier `EnumProjReplace`
    #[project_replace = EnumProjReplace]
    enum Enum {
        Variant,
    }

    #[cfg(all())]
    impl PinnedDrop for Enum {
        fn drop(_this: Pin<&mut Self>) {}
    }
}

fn main() {}

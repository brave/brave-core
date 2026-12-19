// SPDX-License-Identifier: Apache-2.0 OR MIT

use pin_project_lite::pin_project;

struct Other {
    field: u8,
}

pin_project! { //~ ERROR E0308
    struct Struct {
        #[pin]
        field: u8,
    }

    impl PinnedDrop for Other {
        fn drop(_this: Pin<&mut Self>) {}
    }
}

fn main() {}

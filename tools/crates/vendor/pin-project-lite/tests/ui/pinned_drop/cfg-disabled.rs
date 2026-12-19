// SPDX-License-Identifier: Apache-2.0 OR MIT

use pin_project_lite::pin_project;

pin_project! { //~ ERROR E0277
    enum Enum<T> {
        Variant { #[pin] field: T },
    }

    #[cfg(any())]
    impl<T> PinnedDrop for Enum<T> {
        fn drop(_this: Pin<&mut Self>) {}
    }
}

impl<T> Drop for Enum<T> {
    fn drop(&mut self) {}
}

fn main() {}

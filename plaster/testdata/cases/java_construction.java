package org.chromium.chrome.browser.foo;

public class Foo {
    private final Menu mMenu = new Menu(this);

    void build() {
        Menu menu = new Menu(mContext);
        List<Menu> menus = new ArrayList<Menu>();
        Supplier<Menu> supplier = Menu::new;
        Holder<Menu> holder = new Holder<Menu>(new Menu(null));
    }
}

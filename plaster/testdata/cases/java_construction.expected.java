package org.chromium.chrome.browser.foo;

public class Foo {
    private final Menu mMenu = new Menu(this);

    void build() {
        Menu menu = new BraveMenu(mContext);
        List<Menu> menus = new ArrayList<Menu>();
        Supplier<Menu> supplier = BraveMenu::new;
        Holder<Menu> holder = new org.chromium.chrome.browser.BraveHolder<Menu>(new BraveMenu(null));
    }
}

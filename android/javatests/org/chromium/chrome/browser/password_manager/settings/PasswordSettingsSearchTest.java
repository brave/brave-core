// Copyright 2021 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

package org.chromium.chrome.browser.password_manager.settings;

import static androidx.test.espresso.Espresso.onView;
import static androidx.test.espresso.Espresso.openActionBarOverflowOrOptionsMenu;
import static androidx.test.espresso.action.ViewActions.click;
import static androidx.test.espresso.action.ViewActions.closeSoftKeyboard;
import static androidx.test.espresso.action.ViewActions.typeText;
import static androidx.test.espresso.assertion.ViewAssertions.doesNotExist;
import static androidx.test.espresso.assertion.ViewAssertions.matches;
import static androidx.test.espresso.matcher.ViewMatchers.assertThat;
import static androidx.test.espresso.matcher.ViewMatchers.isAssignableFrom;
import static androidx.test.espresso.matcher.ViewMatchers.isDisplayed;
import static androidx.test.espresso.matcher.ViewMatchers.withContentDescription;
import static androidx.test.espresso.matcher.ViewMatchers.withId;
import static androidx.test.espresso.matcher.ViewMatchers.withParent;
import static androidx.test.espresso.matcher.ViewMatchers.withText;

import static org.hamcrest.Matchers.allOf;
import static org.hamcrest.Matchers.anyOf;
import static org.hamcrest.Matchers.is;
import static org.hamcrest.Matchers.not;
import static org.hamcrest.Matchers.nullValue;
import static org.hamcrest.Matchers.sameInstance;

import static org.chromium.base.test.transit.ViewFinder.waitForNoView;
import static org.chromium.base.test.transit.ViewFinder.waitForView;
import static org.chromium.chrome.browser.password_manager.settings.PasswordSettingsTestHelper.ARES_AT_OLYMP;
import static org.chromium.chrome.browser.password_manager.settings.PasswordSettingsTestHelper.DEIMOS_AT_OLYMP;
import static org.chromium.chrome.browser.password_manager.settings.PasswordSettingsTestHelper.GREEK_GODS;
import static org.chromium.chrome.browser.password_manager.settings.PasswordSettingsTestHelper.HADES_AT_UNDERWORLD;
import static org.chromium.chrome.browser.password_manager.settings.PasswordSettingsTestHelper.PHOBOS_AT_OLYMP;
import static org.chromium.chrome.browser.password_manager.settings.PasswordSettingsTestHelper.ZEUS_ON_EARTH;

import android.graphics.ColorFilter;
import android.graphics.drawable.Drawable;
import android.view.MenuItem;
import android.view.View;
import android.widget.LinearLayout;

import androidx.annotation.IdRes;
import androidx.annotation.StringRes;
import androidx.appcompat.view.menu.ActionMenuItemView;
import androidx.core.graphics.drawable.DrawableCompat;
import androidx.preference.PreferenceGroup;
import androidx.preference.PreferenceScreen;
import androidx.test.espresso.Espresso;
import androidx.test.filters.SmallTest;
import androidx.test.platform.app.InstrumentationRegistry;

import org.hamcrest.Matcher;
import org.junit.After;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;

import org.chromium.base.ThreadUtils;
import org.chromium.base.test.BaseActivityTestRule;
import org.chromium.base.test.util.Batch;
import org.chromium.base.test.util.CommandLineFlags;
import org.chromium.base.test.util.Feature;
import org.chromium.chrome.browser.flags.ChromeSwitches;
import org.chromium.chrome.browser.history.HistoryActivity;
import org.chromium.chrome.browser.history.HistoryContentManager;
import org.chromium.chrome.browser.history.StubbedHistoryProvider;
import org.chromium.chrome.browser.settings.SettingsActivityTestRule;
import org.chromium.chrome.test.ChromeJUnit4ClassRunner;
import org.chromium.chrome.test.R;

import java.util.Date;
import java.util.concurrent.atomic.AtomicReference;

/** Tests for the search feature of the "Passwords" settings screen. */
@RunWith(ChromeJUnit4ClassRunner.class)
@Batch(Batch.PER_CLASS)
@CommandLineFlags.Add({ChromeSwitches.DISABLE_FIRST_RUN_EXPERIENCE})
public class PasswordSettingsSearchTest {
    private static final long UI_UPDATING_TIMEOUT_MS = 3000;

    @Rule public MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Rule
    public BaseActivityTestRule<HistoryActivity> mHistoryActivityTestRule =
            new BaseActivityTestRule<>(HistoryActivity.class);

    @Rule
    public SettingsActivityTestRule<PasswordSettings> mSettingsActivityTestRule =
            new SettingsActivityTestRule<>(PasswordSettings.class);

    private final PasswordSettingsTestHelper mTestHelper = new PasswordSettingsTestHelper();

    @After
    public void tearDown() {
        // Ensure the activity is finished before cleanup to prevent state leakage between tests
        try {
            mSettingsActivityTestRule.finishActivity();
        } catch (Exception e) {
            // Activity may already be finished, ignore
        }
        mTestHelper.tearDown();
    }

    /** Check that the search item is visible in the action bar. */
    @Test
    @SmallTest
    @Feature({"Preferences"})
    @SuppressWarnings("AlwaysShowAction") // We need to ensure the icon is in the action bar.
    public void testSearchIconVisibleInActionBar() {
        mTestHelper.setPasswordSource(null); // Initialize empty preferences.
        mTestHelper.startPasswordSettingsFromMainSettings(mSettingsActivityTestRule);
        // Use a more specific matcher that excludes section headers in LinearLayouts
        waitForView(
                allOf(
                        withText(R.string.password_manager_settings_title),
                        not(withParent(isAssignableFrom(LinearLayout.class)))));
        PasswordSettings f = mSettingsActivityTestRule.getFragment();

        // Force the search option into the action bar.
        ThreadUtils.runOnUiThreadBlocking(
                () -> {
                    f.getMenuForTesting()
                            .findItem(R.id.menu_id_search)
                            .setShowAsAction(MenuItem.SHOW_AS_ACTION_ALWAYS);
                });

        onView(withId(R.id.menu_id_search)).check(matches(isDisplayed()));
    }

    /** Check that the search item is visible in the overflow menu. */
    @Test
    @SmallTest
    @Feature({"Preferences"})
    public void testSearchTextInOverflowMenuVisible() {
        mTestHelper.setPasswordSource(null); // Initialize empty preferences.
        mTestHelper.startPasswordSettingsFromMainSettings(mSettingsActivityTestRule);
        // Use a more specific matcher that excludes section headers in LinearLayouts
        waitForView(
                allOf(
                        withText(R.string.password_manager_settings_title),
                        not(withParent(isAssignableFrom(LinearLayout.class)))));
        PasswordSettings f = mSettingsActivityTestRule.getFragment();

        // Force the search option into the overflow menu. The icon has to go first:
        // SettingsMenuHelper.onPrepareOptionsMenu() resets every menu item that has an icon back
        // to SHOW_AS_ACTION_IF_ROOM, and it runs each time the overflow menu is opened.
        ThreadUtils.runOnUiThreadBlocking(
                () -> {
                    MenuItem searchItem = f.getMenuForTesting().findItem(R.id.menu_id_search);
                    searchItem.setIcon(null);
                    searchItem.setShowAsAction(MenuItem.SHOW_AS_ACTION_NEVER);
                });

        // Open the overflow menu.
        openActionBarOverflowOrOptionsMenu(
                InstrumentationRegistry.getInstrumentation().getTargetContext());

        onView(withText(R.string.search)).check(matches(isDisplayed()));
    }

    /** Check that the search filters the list by name. */
    @Test
    @SmallTest
    @Feature({"Preferences"})
    public void testSearchFiltersByUserName() {
        mTestHelper.setPasswordSourceWithMultipleEntries(GREEK_GODS);
        mTestHelper.startPasswordSettingsFromMainSettings(mSettingsActivityTestRule);
        // Search for a string matching multiple user names. Case doesn't need to match.
        onView(withSearchMenuIdOrText()).perform(click());
        onView(withId(R.id.search_src_text))
                .perform(click(), typeText("aREs"), closeSoftKeyboard());

        onView(withText(ARES_AT_OLYMP.getUserName())).check(matches(isDisplayed()));
        onView(withText(PHOBOS_AT_OLYMP.getUserName())).check(matches(isDisplayed()));
        onView(withText(DEIMOS_AT_OLYMP.getUserName())).check(matches(isDisplayed()));
    }

    /**
     * Regression test: while a search is open, a password-store update (e.g. OnLoginsRetained) must
     * not append a second copy of the filtered rows. The results are rendered directly on the
     * preference screen in search mode, and previously were not cleared before re-adding, so
     * repeated updates accumulated duplicate rows.
     */
    @Test
    @SmallTest
    @Feature({"Preferences"})
    public void testSearchResultsNotDuplicatedOnPasswordListUpdate() {
        mTestHelper.setPasswordSourceWithMultipleEntries(GREEK_GODS);
        mTestHelper.startPasswordSettingsFromMainSettings(mSettingsActivityTestRule);

        // "Zeu" matches only Zeus, so the result is shown exactly once.
        onView(withSearchMenuIdOrText()).perform(click());
        onView(withId(R.id.search_src_text)).perform(click(), typeText("Zeu"), closeSoftKeyboard());
        waitForView(allOf(withText(ZEUS_ON_EARTH.getUserName()), isDisplayed()));

        // Simulate a spontaneous password-store update while the search is open. This re-fires
        // passwordListAvailable() (bypassing rebuildPasswordLists()), which is the path that used
        // to append a duplicate row.
        ThreadUtils.runOnUiThreadBlocking(
                () ->
                        PasswordManagerHandlerProvider.getForProfile(
                                        mSettingsActivityTestRule.getFragment().getProfile())
                                .getPasswordManagerHandler()
                                .updatePasswordLists());

        // Loops the main thread until idle, applying the preference rebuild posted by the update
        // above. Matching on the row instead would throw AmbiguousViewMatcherException once the
        // duplicate exists, masking the count assertion below.
        Espresso.onIdle();

        PasswordSettings fragment = mSettingsActivityTestRule.getFragment();
        ThreadUtils.runOnUiThreadBlocking(
                () ->
                        assertThat(
                                "Filtered results on the preference screen",
                                countPasswordEntries(fragment.getPreferenceScreen()),
                                is(1)));
    }

    /** Check that the search filters the list by URL. */
    @Test
    @SmallTest
    @Feature({"Preferences"})
    public void testSearchFiltersByUrl() {
        mTestHelper.setPasswordSourceWithMultipleEntries(GREEK_GODS);
        mTestHelper.startPasswordSettingsFromMainSettings(mSettingsActivityTestRule);

        // Search for a string that matches multiple URLs. Case doesn't need to match.
        onView(withSearchMenuIdOrText()).perform(click());
        onView(withId(R.id.search_src_text))
                .perform(click(), typeText("Olymp"), closeSoftKeyboard());

        onView(withText(ARES_AT_OLYMP.getUserName())).check(matches(isDisplayed()));
        onView(withText(PHOBOS_AT_OLYMP.getUserName())).check(matches(isDisplayed()));
        onView(withText(DEIMOS_AT_OLYMP.getUserName())).check(matches(isDisplayed()));
        onView(withText(ZEUS_ON_EARTH.getUserName())).check(doesNotExist());
        onView(withText(HADES_AT_UNDERWORLD.getUrl())).check(doesNotExist());
    }

    /** Check that the search filters the list by URL. */
    @Test
    @SmallTest
    @Feature({"Preferences"})
    public void testSearchDisplaysNoResultMessageIfSearchTurnsUpEmpty() {
        mTestHelper.setPasswordSourceWithMultipleEntries(GREEK_GODS);
        mTestHelper.startPasswordSettingsFromMainSettings(mSettingsActivityTestRule);

        // Open the search which should hide the Account link.
        onView(withSearchMenuIdOrText()).perform(click());

        // Search for a string that matches nothing which should leave the results entirely blank.
        onView(withId(R.id.search_src_text))
                .perform(click(), typeText("Mars"), closeSoftKeyboard());

        for (SavedPasswordEntry god : GREEK_GODS) {
            onView(allOf(withText(god.getUserName()), withText(god.getUrl())))
                    .check(doesNotExist());
        }
        onView(withText(R.string.saved_passwords_none_text)).check(doesNotExist());
        // Check the message for no result.
        onView(withText(R.string.password_no_result)).check(matches(isDisplayed()));
    }

    /** Check that triggering the search hides all non-password prefs. */
    @Test
    @SmallTest
    @Feature({"Preferences"})
    public void testSearchIconClickedHidesExceptionsTemporarily() {
        mTestHelper.setPasswordExceptions(new String[] {"http://exclu.de", "http://not-inclu.de"});
        mTestHelper.startPasswordSettingsFromMainSettings(mSettingsActivityTestRule);

        onView(withText(R.string.section_saved_passwords_exceptions)).check(matches(isDisplayed()));

        onView(withSearchMenuIdOrText()).perform(click());
        onView(withId(R.id.search_src_text)).perform(click(), closeSoftKeyboard());

        onView(withText(R.string.section_saved_passwords_exceptions)).check(doesNotExist());

        onView(withContentDescription(R.string.abc_action_bar_up_description)).perform(click());
        waitForView(allOf(withText(R.string.section_saved_passwords_exceptions), isDisplayed()));

        onView(withText(R.string.section_saved_passwords_exceptions)).check(matches(isDisplayed()));
    }

    /** Check that triggering the search hides all non-password prefs. */
    @Test
    @SmallTest
    @Feature({"Preferences"})
    public void testSearchIconClickedHidesGeneralPrefs() {
        mTestHelper.setPasswordSource(ZEUS_ON_EARTH);
        mTestHelper.startPasswordSettingsFromMainSettings(mSettingsActivityTestRule);
        final PasswordSettings prefs = mSettingsActivityTestRule.getFragment();
        final AtomicReference<Boolean> menuInitiallyVisible = new AtomicReference<>();
        ThreadUtils.runOnUiThreadBlocking(
                () ->
                        menuInitiallyVisible.set(
                                prefs.getToolbarForTesting().isOverflowMenuShowing()));

        onView(withText(R.string.password_settings_save_passwords)).check(matches(isDisplayed()));

        if (menuInitiallyVisible.get()) { // Check overflow menu only on large screens that have it.
            onView(withContentDescription(R.string.abc_action_menu_overflow_description))
                    .check(matches(isDisplayed()));
        }

        onView(withSearchMenuIdOrText()).perform(click());

        onView(withText(R.string.password_settings_save_passwords)).check(doesNotExist());
        waitForNoView(
                withParent(withContentDescription(R.string.abc_action_menu_overflow_description)));

        onView(withContentDescription(R.string.abc_action_bar_up_description)).perform(click());
        if (menuInitiallyVisible.get()) { // If the overflow menu was there, it should be restored.
            waitForView(withContentDescription(R.string.abc_action_menu_overflow_description));
            onView(withContentDescription(R.string.abc_action_menu_overflow_description))
                    .check(matches(isDisplayed()));
        }
    }

    /** Check that closing the search via back button brings back all non-password prefs. */
    @Test
    @SmallTest
    @Feature({"Preferences"})
    public void testSearchBarBackButtonRestoresGeneralPrefs() {
        mTestHelper.setPasswordSourceWithMultipleEntries(GREEK_GODS);
        mTestHelper.startPasswordSettingsFromMainSettings(mSettingsActivityTestRule);

        onView(withSearchMenuIdOrText()).perform(click());
        onView(withId(R.id.search_src_text)).perform(click(), typeText("Zeu"), closeSoftKeyboard());

        onView(withText(R.string.password_settings_save_passwords)).check(doesNotExist());

        onView(withContentDescription(R.string.abc_action_bar_up_description)).perform(click());
        waitForView(allOf(withText(R.string.password_settings_save_passwords), isDisplayed()));

        onView(withText(R.string.password_settings_save_passwords)).check(matches(isDisplayed()));

        onView(withId(R.id.menu_id_search)).check(matches(isDisplayed()));
    }

    /**
     * Check that the system back gesture/button (not the toolbar arrow) collapses the search and
     * brings back all non-password prefs. Unlike the up-arrow, this routes through the fragment's
     * OnBackPressedCallback, which is the path that regressed.
     */
    @Test
    @SmallTest
    @Feature({"Preferences"})
    public void testSystemBackRestoresGeneralPrefs() {
        mTestHelper.setPasswordSourceWithMultipleEntries(GREEK_GODS);
        mTestHelper.startPasswordSettingsFromMainSettings(mSettingsActivityTestRule);

        onView(withSearchMenuIdOrText()).perform(click());
        onView(withId(R.id.search_src_text)).perform(click(), typeText("Zeu"), closeSoftKeyboard());

        onView(withText(R.string.password_settings_save_passwords)).check(doesNotExist());

        Espresso.pressBack();
        waitForView(allOf(withText(R.string.password_settings_save_passwords), isDisplayed()));

        onView(withText(R.string.password_settings_save_passwords)).check(matches(isDisplayed()));

        onView(withId(R.id.menu_id_search)).check(matches(isDisplayed()));
    }

    /** Check that clearing the search also hides the clear button. */
    @Test
    @SmallTest
    @Feature({"Preferences"})
    public void testSearchViewCloseIconExistsOnlyToClearQueries() {
        mTestHelper.setPasswordSourceWithMultipleEntries(GREEK_GODS);
        mTestHelper.startPasswordSettingsFromMainSettings(mSettingsActivityTestRule);

        // Trigger search which shouldn't have the button yet.
        onView(withSearchMenuIdOrText()).perform(click());
        waitForNoView(withId(R.id.search_close_btn));

        // Type something and see the button appear.
        onView(withId(R.id.search_src_text))
                // Trigger search which shouldn't have the button yet.
                .perform(click(), typeText("Zeu"), closeSoftKeyboard());
        onView(withId(R.id.search_close_btn)).check(matches(isDisplayed()));

        // Clear the search which should hide the button again.
        onView(withId(R.id.search_close_btn)).perform(click()); // Clear search.
        waitForNoView(withId(R.id.search_close_btn));
    }

    /**
     * Check that the changed color of the loaded Drawable does not persist for other uses of the
     * drawable. This is not implicitly true as a loaded Drawable is by default only a reference to
     * the globally defined resource.
     */
    @Test
    @SmallTest
    @Feature({"Preferences"})
    public void testSearchIconColorAffectsOnlyLocalSearchDrawable() {
        // Open the password preferences and remember the applied color filter.
        mTestHelper.startPasswordSettingsFromMainSettings(mSettingsActivityTestRule);
        final PasswordSettings f = mSettingsActivityTestRule.getFragment();
        onView(withId(R.id.search_button)).check(matches(isDisplayed()));
        final AtomicReference<ColorFilter> passwordSearchFilter = new AtomicReference<>();
        ThreadUtils.runOnUiThreadBlocking(
                () -> {
                    Drawable drawable =
                            f.getMenuForTesting().findItem(R.id.menu_id_search).getIcon();
                    passwordSearchFilter.set(DrawableCompat.getColorFilter(drawable));
                });

        // Now launch a non-empty History activity.
        StubbedHistoryProvider mHistoryProvider = new StubbedHistoryProvider();
        mHistoryProvider.addItem(StubbedHistoryProvider.createHistoryItem(0, new Date().getTime()));
        mHistoryProvider.addItem(StubbedHistoryProvider.createHistoryItem(1, new Date().getTime()));
        HistoryContentManager.setProviderForTests(mHistoryProvider);
        mHistoryActivityTestRule.launchActivity(null);

        // Find the search view to ensure that the set color filter is different from the saved one.
        final AtomicReference<ColorFilter> historySearchFilter = new AtomicReference<>();
        onView(withId(R.id.search_menu_id)).check(matches(isDisplayed()));
        onView(withId(R.id.search_menu_id))
                .check(
                        (searchMenuItem, e) -> {
                            Drawable drawable =
                                    ((ActionMenuItemView) searchMenuItem).getItemData().getIcon();
                            historySearchFilter.set(DrawableCompat.getColorFilter(drawable));
                            assertThat(
                                    historySearchFilter.get(),
                                    anyOf(
                                            is(nullValue()),
                                            is(not(sameInstance(passwordSearchFilter.get())))));
                        });

        // Close the activity and check that the icon in the password preferences has not changed.
        mHistoryActivityTestRule.getActivity().finish();
        ThreadUtils.runOnUiThreadBlocking(
                () -> {
                    ColorFilter colorFilter =
                            DrawableCompat.getColorFilter(
                                    f.getMenuForTesting().findItem(R.id.menu_id_search).getIcon());
                    assertThat(
                            colorFilter,
                            anyOf(is(nullValue()), is(sameInstance(passwordSearchFilter.get()))));
                    assertThat(
                            colorFilter,
                            anyOf(
                                    is(nullValue()),
                                    is(not(sameInstance(historySearchFilter.get())))));
                });
    }

    /**
     * Regression test: in search mode the results are added straight to the preference screen, so
     * they have to be cleared before the XML preferences are restored on the way out. Otherwise the
     * restored list shows every matched entry twice.
     *
     * <p>This is asserted on the preference tree, not on the view hierarchy: the leftover rows get
     * no explicit order, so they sort after every XML preference (order 8 at most) and end up below
     * the fold on all but the tallest screens. Counting views therefore passes even when the bug is
     * present.
     */
    @Test
    @SmallTest
    @Feature({"Preferences"})
    public void testNoDuplicatesOnMainScreenAfterSearch() {
        mTestHelper.setPasswordSourceWithMultipleEntries(GREEK_GODS);
        mTestHelper.startPasswordSettingsFromMainSettings(mSettingsActivityTestRule);

        // Open search
        onView(withSearchMenuIdOrText()).perform(click());
        onView(withId(R.id.search_src_text)).perform(click(), closeSoftKeyboard());

        onView(withText(R.string.password_settings_save_passwords)).check(doesNotExist());

        // Go back from search results to main passwords preferences
        onView(withContentDescription(R.string.abc_action_bar_up_description)).perform(click());
        waitForView(allOf(withText(R.string.password_settings_save_passwords), isDisplayed()));

        PasswordSettings fragment = mSettingsActivityTestRule.getFragment();
        ThreadUtils.runOnUiThreadBlocking(
                () -> {
                    PreferenceScreen screen = fragment.getPreferenceScreen();
                    assertThat(
                            "Leftover search results directly on the preference screen",
                            countPasswordEntries(screen),
                            is(0));
                    PreferenceGroup savedPasswords =
                            screen.findPreference(
                                    PasswordSettings.PREF_KEY_CATEGORY_SAVED_PASSWORDS);
                    assertThat(
                            "Entries in the saved passwords category",
                            countPasswordEntries(savedPasswords),
                            is(GREEK_GODS.length));
                });
    }

    /** Counts the {@link PasswordEntryPreference} children directly inside {@code group}. */
    private static int countPasswordEntries(PreferenceGroup group) {
        int count = 0;
        for (int i = 0; i < group.getPreferenceCount(); i++) {
            if (group.getPreference(i) instanceof PasswordEntryPreference) count++;
        }
        return count;
    }

    /**
     * Looks for the search icon by id or by its title.
     *
     * @return Returns either the icon button or the menu option.
     */
    private static Matcher<View> withSearchMenuIdOrText() {
        return withMenuIdOrText(R.id.menu_id_search, R.string.search);
    }

    /**
     * Looks for the icon by id. If it cannot be found, it's probably hidden in the overflow menu.
     * In that case, open the menu and search for its title.
     *
     * @return Returns either the icon button or the menu option.
     */
    private static Matcher<View> withMenuIdOrText(@IdRes int actionId, @StringRes int actionLabel) {
        Matcher<View> matcher = withId(actionId);
        try {
            Espresso.onView(matcher).check(matches(isDisplayed()));
            return matcher;
        } catch (Exception NoMatchingViewException) {
            openActionBarOverflowOrOptionsMenu(
                    InstrumentationRegistry.getInstrumentation().getTargetContext());
            return withText(actionLabel);
        }
    }
}

/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.bookmarks;

import static androidx.test.espresso.Espresso.onView;
import static androidx.test.espresso.action.ViewActions.click;
import static androidx.test.espresso.matcher.RootMatchers.isDialog;
import static androidx.test.espresso.matcher.ViewMatchers.withId;

import static org.hamcrest.Matchers.is;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;

import android.app.Activity;
import android.view.View;

import androidx.recyclerview.widget.RecyclerView;
import androidx.test.filters.MediumTest;

import org.junit.After;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;

import org.chromium.base.ContextUtils;
import org.chromium.base.ThreadUtils;
import org.chromium.base.test.util.ApplicationTestUtils;
import org.chromium.base.test.util.Batch;
import org.chromium.base.test.util.CallbackHelper;
import org.chromium.base.test.util.CommandLineFlags;
import org.chromium.base.test.util.Criteria;
import org.chromium.base.test.util.CriteriaHelper;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.ChromeTabbedActivity;
import org.chromium.chrome.browser.app.bookmarks.BookmarkActivity;
import org.chromium.chrome.browser.app.bookmarks.BraveBookmarkActivity;
import org.chromium.chrome.browser.flags.ChromeSwitches;
import org.chromium.chrome.browser.profiles.ProfileManager;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.tab.TabObserver;
import org.chromium.chrome.browser.ui.native_page.NativePage;
import org.chromium.chrome.test.ChromeJUnit4ClassRunner;
import org.chromium.chrome.test.ChromeTabbedActivityTestRule;
import org.chromium.chrome.test.util.BookmarkTestUtil;
import org.chromium.components.bookmarks.BookmarkId;
import org.chromium.ui.base.WindowAndroid;
import org.chromium.url.GURL;

import java.io.File;
import java.io.FileWriter;
import java.io.IOException;
import java.util.ArrayList;
import java.util.concurrent.atomic.AtomicInteger;

/**
 * Tests that importing bookmarks updates the bookmark manager without restarting its activity or
 * reloading its tab.
 */
@RunWith(ChromeJUnit4ClassRunner.class)
@CommandLineFlags.Add({ChromeSwitches.DISABLE_FIRST_RUN_EXPERIENCE})
@Batch(Batch.PER_CLASS)
public class BraveBookmarkImportTest {
    private static final String IMPORTED_URL = "https://example.com/brave-bookmark-import-test";
    private static final String IMPORTED_TITLE = "Brave bookmark import test";

    @Rule
    public final ChromeTabbedActivityTestRule mActivityTestRule =
            new ChromeTabbedActivityTestRule();

    private final CallbackHelper mModelChangedWithImport = new CallbackHelper();
    private BookmarkModel mBookmarkModel;
    private BookmarkModelObserver mObserver;
    private File mImportFile;
    private BraveBookmarkActivity mBookmarkActivity;

    @Before
    public void setUp() throws IOException {
        mActivityTestRule.startMainActivityOnBlankPage();
        BookmarkTestUtil.waitForBookmarkModelLoaded();

        mImportFile =
                File.createTempFile(
                        "bookmarks", ".html", ContextUtils.getApplicationContext().getCacheDir());
        try (FileWriter writer = new FileWriter(mImportFile)) {
            writer.write(
                    "<!DOCTYPE NETSCAPE-Bookmark-file-1>\n"
                            + "<META HTTP-EQUIV=\"Content-Type\""
                            + " CONTENT=\"text/html; charset=UTF-8\">\n"
                            + "<TITLE>Bookmarks</TITLE>\n"
                            + "<H1>Bookmarks</H1>\n"
                            + "<DL><p>\n"
                            + "    <DT><A HREF=\""
                            + IMPORTED_URL
                            + "\">"
                            + IMPORTED_TITLE
                            + "</A>\n"
                            + "</DL><p>\n");
        }

        ThreadUtils.runOnUiThreadBlocking(
                () -> {
                    mBookmarkModel =
                            BookmarkModel.getForProfile(ProfileManager.getLastUsedRegularProfile());
                    mObserver =
                            new BookmarkModelObserver() {
                                @Override
                                public void bookmarkModelChanged() {
                                    if (mBookmarkModel.isBookmarked(new GURL(IMPORTED_URL))) {
                                        mModelChangedWithImport.notifyCalled();
                                    }
                                }
                            };
                    mBookmarkModel.addObserver(mObserver);
                });
    }

    @After
    public void tearDown() {
        if (mBookmarkActivity != null) {
            ApplicationTestUtils.finishActivity(mBookmarkActivity);
            mBookmarkActivity = null;
        }
        ThreadUtils.runOnUiThreadBlocking(
                () -> {
                    mBookmarkModel.removeObserver(mObserver);
                    mBookmarkModel.removeAllUserBookmarks();
                });
        mImportFile.delete();
    }

    @Test
    @MediumTest
    public void testImportNotifiesBookmarkModelObservers() throws Exception {
        importBookmarks(mActivityTestRule.getActivity().getWindowAndroid());

        mModelChangedWithImport.waitForFirst();
    }

    @Test
    @MediumTest
    public void testImportRefreshesOpenBookmarkManager() throws Exception {
        ChromeTabbedActivity tabbedActivity = mActivityTestRule.getActivity();
        Tab tab = ThreadUtils.runOnUiThreadBlocking(tabbedActivity::getActivityTab);
        boolean isTablet = tabbedActivity.isTablet();

        // The bookmark bar is empty, so the import adds the bookmark directly to it.
        BookmarkId bookmarkBarId =
                ThreadUtils.runOnUiThreadBlocking(() -> mBookmarkModel.getDesktopFolderId());
        ThreadUtils.runOnUiThreadBlocking(
                () ->
                        new BookmarkManagerOpenerImpl()
                                .showBookmarkManager(
                                        tabbedActivity,
                                        tab,
                                        ProfileManager.getLastUsedRegularProfile(),
                                        bookmarkBarId));

        // On tablets the manager is a native page in the current tab. On phones it's an activity.
        Activity managerActivity;
        WindowAndroid managerWindow;
        if (isTablet) {
            CriteriaHelper.pollUiThread(
                    () ->
                            Criteria.checkThat(
                                    tab.getNativePage() instanceof BookmarkPage, is(true)));
            managerActivity = tabbedActivity;
            managerWindow = tabbedActivity.getWindowAndroid();
        } else {
            BookmarkActivity bookmarkActivity = BookmarkTestUtil.waitForBookmarkActivity();
            assertTrue(bookmarkActivity instanceof BraveBookmarkActivity);
            mBookmarkActivity = (BraveBookmarkActivity) bookmarkActivity;
            managerActivity = mBookmarkActivity;
            managerWindow = mBookmarkActivity.getWindowAndroidForTesting();
        }
        RecyclerView items =
                ThreadUtils.runOnUiThreadBlocking(
                        () -> managerActivity.findViewById(R.id.selectable_list_recycler_view));
        NativePage nativePage = ThreadUtils.runOnUiThreadBlocking(tab::getNativePage);
        AtomicInteger pageLoadsStarted = new AtomicInteger();
        TabObserver tabObserver =
                new TabObserver() {
                    @Override
                    public void onPageLoadStarted(Tab observedTab, GURL url) {
                        pageLoadsStarted.incrementAndGet();
                    }
                };
        ThreadUtils.runOnUiThreadBlocking(() -> tab.addObserver(tabObserver));

        // Import the way the manager does after the user picks a file.
        importBookmarks(managerWindow);
        mModelChangedWithImport.waitForFirst();

        // Close the import result dialog, which used to reload the tab or restart the activity.
        onView(withId(R.id.btn_close)).inRoot(isDialog()).perform(click());

        CriteriaHelper.pollUiThread(
                () -> Criteria.checkThat(hasViewWithText(items, IMPORTED_TITLE), is(true)));
        ThreadUtils.runOnUiThreadBlocking(
                () -> {
                    tab.removeObserver(tabObserver);
                    assertFalse(managerActivity.isFinishing());
                    assertFalse(tabbedActivity.isFinishing());
                    assertSame(tab, tabbedActivity.getActivityTab());
                    assertSame(nativePage, tab.getNativePage());
                    assertSame(
                            items,
                            managerActivity.findViewById(R.id.selectable_list_recycler_view));
                });
        assertEquals(0, pageLoadsStarted.get());
    }

    private void importBookmarks(WindowAndroid window) {
        ThreadUtils.runOnUiThreadBlocking(
                () ->
                        ((BraveBookmarkModel) mBookmarkModel)
                                .importBookmarks(window, mImportFile.getPath()));
    }

    private static boolean hasViewWithText(View view, String text) {
        ArrayList<View> views = new ArrayList<>();
        view.findViewsWithText(views, text, View.FIND_VIEWS_WITH_TEXT);
        return !views.isEmpty();
    }
}

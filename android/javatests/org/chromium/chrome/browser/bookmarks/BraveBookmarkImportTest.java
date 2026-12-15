/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.bookmarks;

import androidx.test.filters.MediumTest;

import org.junit.After;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;

import org.chromium.base.ContextUtils;
import org.chromium.base.ThreadUtils;
import org.chromium.base.test.util.Batch;
import org.chromium.base.test.util.CallbackHelper;
import org.chromium.base.test.util.CommandLineFlags;
import org.chromium.chrome.browser.flags.ChromeSwitches;
import org.chromium.chrome.browser.profiles.ProfileManager;
import org.chromium.chrome.test.ChromeJUnit4ClassRunner;
import org.chromium.chrome.test.ChromeTabbedActivityTestRule;
import org.chromium.chrome.test.util.BookmarkTestUtil;
import org.chromium.url.GURL;

import java.io.File;
import java.io.FileWriter;
import java.io.IOException;

/**
 * Tests that importing bookmarks notifies {@link BookmarkModelObserver}s, which the bookmark
 * manager relies on to refresh its list.
 */
@RunWith(ChromeJUnit4ClassRunner.class)
@CommandLineFlags.Add({ChromeSwitches.DISABLE_FIRST_RUN_EXPERIENCE})
@Batch(Batch.PER_CLASS)
public class BraveBookmarkImportTest {
    private static final String IMPORTED_URL = "https://example.com/brave-bookmark-import-test";

    @Rule
    public final ChromeTabbedActivityTestRule mActivityTestRule =
            new ChromeTabbedActivityTestRule();

    private final CallbackHelper mModelChangedWithImport = new CallbackHelper();
    private BookmarkModel mBookmarkModel;
    private BookmarkModelObserver mObserver;
    private File mImportFile;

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
                            + "\">Imported</A>\n"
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
        ThreadUtils.runOnUiThreadBlocking(() -> mBookmarkModel.removeObserver(mObserver));
        mImportFile.delete();
    }

    @Test
    @MediumTest
    public void testImportNotifiesBookmarkModelObservers() throws Exception {
        ThreadUtils.runOnUiThreadBlocking(
                () ->
                        ((BraveBookmarkModel) mBookmarkModel)
                                .importBookmarks(
                                        mActivityTestRule.getActivity().getWindowAndroid(),
                                        mImportFile.getPath()));

        mModelChangedWithImport.waitForFirst();
    }
}

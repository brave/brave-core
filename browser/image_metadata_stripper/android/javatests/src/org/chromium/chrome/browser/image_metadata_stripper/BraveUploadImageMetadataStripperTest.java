/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.image_metadata_stripper;

import static org.chromium.chrome.browser.image_metadata_stripper.BraveImageMetadataStripperTestUtils.STRIP_IMAGE_METADATA_FEATURE;
import static org.chromium.chrome.browser.image_metadata_stripper.BraveImageMetadataStripperTestUtils.TEST_DATA_DIR;
import static org.chromium.chrome.browser.image_metadata_stripper.BraveImageMetadataStripperTestUtils.TEST_IMAGE_FILE_NAME;
import static org.chromium.chrome.browser.image_metadata_stripper.BraveImageMetadataStripperTestUtils.containsFbmd;
import static org.chromium.chrome.browser.image_metadata_stripper.BraveImageMetadataStripperTestUtils.getTestImageFile;
import static org.chromium.chrome.browser.image_metadata_stripper.BraveImageMetadataStripperTestUtils.readAllBytes;
import static org.chromium.chrome.browser.image_metadata_stripper.BraveImageMetadataStripperTestUtils.readOriginalImageBytes;

import android.app.Activity;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Intent;
import android.net.Uri;
import android.provider.MediaStore;
import android.util.Base64;

import androidx.test.filters.LargeTest;

import org.junit.After;
import org.junit.Assert;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;

import org.chromium.base.ThreadUtils;
import org.chromium.base.test.util.Batch;
import org.chromium.base.test.util.CommandLineFlags;
import org.chromium.base.test.util.CriteriaHelper;
import org.chromium.base.test.util.Feature;
import org.chromium.base.test.util.Features.DisableFeatures;
import org.chromium.base.test.util.Features.EnableFeatures;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.flags.ChromeSwitches;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.test.ChromeJUnit4ClassRunner;
import org.chromium.chrome.test.transit.AutoResetCtaTransitTestRule;
import org.chromium.chrome.test.transit.ChromeTransitTestRules;
import org.chromium.content_public.browser.WebContents;
import org.chromium.content_public.browser.test.util.DOMUtils;
import org.chromium.content_public.browser.test.util.JavaScriptUtils;
import org.chromium.net.test.EmbeddedTestServer;
import org.chromium.ui.base.ActivityWindowAndroid;
import org.chromium.ui.base.IntentRequestTracker;
import org.chromium.ui.base.SelectFileDialog;
import org.chromium.ui.base.WindowAndroid;

import java.io.IOException;
import java.io.OutputStream;

/**
 * End-to-end coverage of the native file-upload image metadata stripping path on Android. This is
 * the Android counterpart of the desktop browser test in {@code
 * brave/browser/file_select/brave_file_select_image_metadata_stripper_browsertest.cc}.
 *
 * <p>A real {@code <input type="file">} click is driven through {@link SelectFileDialog}: the
 * picker intent is intercepted with a fake {@link WindowAndroid} and answered with the JPEG fixture
 * that carries a Facebook FBMD IPTC record. The bytes that the page ends up with (i.e. what would
 * get uploaded) are then read back via the File API and checked for the FBMD marker.
 */
@RunWith(ChromeJUnit4ClassRunner.class)
@CommandLineFlags.Add({ChromeSwitches.DISABLE_FIRST_RUN_EXPERIENCE})
// Enabling ANDROID_BOTTOM_BAR short-circuits BottomToolbarConfiguration's small-screen check
// (which would otherwise query a null Activity) so the transit framework can reach a
// WebPageStation during startOnBlankPage().
@EnableFeatures(ChromeFeatureList.ANDROID_BOTTOM_BAR)
@Batch(Batch.PER_CLASS)
public class BraveUploadImageMetadataStripperTest {
    private static final String UPLOAD_PAGE_PATH = "/" + TEST_DATA_DIR + "upload_form.html";

    // The id of the <input type="file"> element in upload_form.html.
    private static final String FILE_INPUT_ID = "fileinput";

    @Rule
    public final AutoResetCtaTransitTestRule mActivityTestRule =
            ChromeTransitTestRules.fastAutoResetCtaActivityRule();

    private EmbeddedTestServer mTestServer;
    private FakeWindowAndroid mFakeWindow;

    // A MediaStore content URI for the fixture. Its path has no file extension, so the stripper
    // can only accept it through the content-URI MIME check, and SelectFileDialog does not reject
    // it as an app-owned URI the way it rejects this APK's own content provider.
    private Uri mImageContentUri;

    /**
     * A {@link WindowAndroid} that captures the file picker intent instead of launching it, so the
     * test can answer it with a chosen file. Mirrors the helper in the upstream
     * SelectFileDialogTest.
     */
    private static class FakeWindowAndroid extends ActivityWindowAndroid {
        public Intent lastIntent;
        public WindowAndroid.IntentCallback lastCallback;

        FakeWindowAndroid(Activity activity) {
            super(
                    activity,
                    /* listenToActivityState= */ true,
                    IntentRequestTracker.createFromActivity(activity),
                    /* insetObserver= */ null,
                    /* occlusionTrackingAllowed= */ true);
        }

        // WindowAndroid.showIntent() (what SelectFileDialog calls) dispatches through the
        // activity's IntentRequestTracker, not the overridable showCancelableIntent(). Overriding
        // showIntent is what stops the real picker from opening and lets the test answer the
        // selection itself.
        @Override
        public boolean showIntent(Intent intent, IntentCallback callback, Integer errorId) {
            lastIntent = intent;
            lastCallback = callback;
            return true;
        }

        // Report no camera/recorder activities so the chooser skips the capture-permission prompt
        // and goes straight to the file picker intent the test intercepts above.
        @Override
        public boolean canResolveActivity(Intent intent) {
            return false;
        }
    }

    @Before
    public void setUp() throws Exception {
        mActivityTestRule.startOnBlankPage();
        mTestServer = mActivityTestRule.getTestServer();
        publishTestImageToMediaStore();
        ThreadUtils.runOnUiThreadBlocking(
                () -> {
                    mFakeWindow = new FakeWindowAndroid(mActivityTestRule.getActivity());
                    SelectFileDialog.setWindowAndroidForTests(mFakeWindow);
                });
    }

    @After
    public void tearDown() {
        if (mImageContentUri != null) {
            mActivityTestRule
                    .getActivity()
                    .getContentResolver()
                    .delete(mImageContentUri, null, null);
            mImageContentUri = null;
        }
        ThreadUtils.runOnUiThreadBlocking(
                () -> {
                    if (mFakeWindow != null) {
                        mFakeWindow.destroy();
                        mFakeWindow = null;
                    }
                });
    }

    /**
     * Opens the upload form in a fresh tab. The tab is created here, after the per-test feature
     * flag is in effect, so the native {@code FileUploadController} is created with the right
     * feature state.
     */
    private WebContents openUploadTab() {
        Tab tab =
                mActivityTestRule
                        .getActivityTestRule()
                        .loadUrlInNewTab(mTestServer.getURL(UPLOAD_PAGE_PATH));
        WebContents webContents = tab.getWebContents();
        DOMUtils.waitForNonZeroNodeBounds(webContents, FILE_INPUT_ID);
        return webContents;
    }

    /**
     * Inserts the fixture into the system MediaStore. The resulting URI looks like {@code
     * content://media/external/images/media/N}: no {@code .jpg} extension, MIME type {@code
     * image/jpeg}, and owned by the media provider rather than this app.
     */
    private void publishTestImageToMediaStore() throws IOException {
        ContentResolver resolver = mActivityTestRule.getActivity().getContentResolver();
        ContentValues values = new ContentValues();
        values.put(MediaStore.Images.Media.DISPLAY_NAME, TEST_IMAGE_FILE_NAME);
        values.put(MediaStore.Images.Media.MIME_TYPE, "image/jpeg");
        values.put(MediaStore.Images.Media.IS_PENDING, 1);
        mImageContentUri = resolver.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values);
        Assert.assertNotNull("MediaStore did not accept the test image", mImageContentUri);
        try (OutputStream out = resolver.openOutputStream(mImageContentUri)) {
            Assert.assertNotNull(out);
            out.write(readAllBytes(getTestImageFile()));
        }
        values.clear();
        values.put(MediaStore.Images.Media.IS_PENDING, 0);
        resolver.update(mImageContentUri, values, null, null);
    }

    /**
     * Clicks the file input, answers the intercepted picker intent with the content URI and waits
     * for the renderer to see the selection.
     */
    private void selectFile(WebContents webContents) throws Exception {
        Assert.assertTrue(DOMUtils.clickNode(webContents, FILE_INPUT_ID));

        // Wait for SelectFileDialog to send (into our fake window) the picker intent.
        CriteriaHelper.pollInstrumentationThread(
                () -> mFakeWindow.lastCallback != null,
                "SelectFileDialog never sent a picker intent.");

        // Answer the picker with the chosen file, as the OS would on a successful selection.
        final WindowAndroid.IntentCallback callback = mFakeWindow.lastCallback;
        final Intent result =
                new Intent()
                        .setData(mImageContentUri)
                        .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        ThreadUtils.runOnUiThreadBlocking(
                () -> callback.onIntentCompleted(Activity.RESULT_OK, result));

        // The selection flows through async tasks and the (async) native strip before the renderer
        // updates input.files, so poll until the file lands.
        CriteriaHelper.pollInstrumentationThread(
                () -> getSelectedFileCount(webContents) == 1,
                "The selected file never reached the renderer.");

        mFakeWindow.lastIntent = null;
        mFakeWindow.lastCallback = null;
    }

    private int getSelectedFileCount(WebContents webContents) throws Exception {
        return Integer.parseInt(
                JavaScriptUtils.executeJavaScriptAndWaitForResult(
                        webContents,
                        "document.getElementById('" + FILE_INPUT_ID + "').files.length"));
    }

    /** Reads the bytes of the first selected file back via the File API. */
    private byte[] readSelectedFileBytes(WebContents webContents) throws Exception {
        String base64 =
                JavaScriptUtils.runJavascriptWithAsyncResult(
                        webContents,
                        "(async () => {"
                                + "  const file = document.getElementById('"
                                + FILE_INPUT_ID
                                + "').files[0];"
                                + "  const bytes = new Uint8Array(await file.arrayBuffer());"
                                + "  let binary = '';"
                                + "  for (let i = 0; i < bytes.length; i++) {"
                                + "    binary += String.fromCharCode(bytes[i]);"
                                + "  }"
                                + "  window.domAutomationController.send(btoa(binary));"
                                + "})()");
        // The async result comes back as a JSON string, i.e. wrapped in double quotes.
        if (base64.length() >= 2 && base64.startsWith("\"") && base64.endsWith("\"")) {
            base64 = base64.substring(1, base64.length() - 1);
        }
        return Base64.decode(base64, Base64.DEFAULT);
    }

    @Test
    @LargeTest
    @Feature({"Uploads"})
    @EnableFeatures(STRIP_IMAGE_METADATA_FEATURE)
    public void testRemovesFbmdMetadataFromUploadedJpegImage() throws Exception {
        byte[] originalContents = readOriginalImageBytes();
        // Sanity check the fixture actually carries an FBMD record to strip.
        Assert.assertTrue(
                "Test fixture should carry an FBMD record", containsFbmd(originalContents));

        WebContents webContents = openUploadTab();
        selectFile(webContents);

        byte[] uploadedContents = readSelectedFileBytes(webContents);
        Assert.assertFalse(
                "FBMD metadata should have been stripped before upload",
                containsFbmd(uploadedContents));
        Assert.assertEquals(
                "Stripping should not change the file size",
                originalContents.length,
                uploadedContents.length);
    }

    @Test
    @LargeTest
    @Feature({"Uploads"})
    @DisableFeatures(STRIP_IMAGE_METADATA_FEATURE)
    public void testDoesNotStripMetadataWhenFeatureDisabled() throws Exception {
        WebContents webContents = openUploadTab();
        selectFile(webContents);

        byte[] uploadedContents = readSelectedFileBytes(webContents);
        Assert.assertTrue(
                "FBMD metadata should be preserved when the feature is disabled",
                containsFbmd(uploadedContents));
    }
}

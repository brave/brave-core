/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.image_metadata_stripper;

import org.chromium.base.test.util.UrlUtils;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;

/**
 * Shared constants and helpers for the Android image metadata stripper instrumentation tests
 * (download and upload flows).
 */
public final class BraveImageMetadataStripperTestUtils {
    /**
     * Name of the feature that enables image metadata stripping.
     */
    public static final String STRIP_IMAGE_METADATA_FEATURE = "StripImageMetadataV1";

    // The "real" JPEG fixture shared with the desktop browser tests. It carries a Facebook FBMD
    // record inside its IPTC metadata that the stripper is expected to scrub.
    public static final String TEST_IMAGE_FILE_NAME = "fbmd_test_image.jpg";

    public static final String TEST_DATA_DIR = "brave/test/data/image_metadata_stripper/";

    // The ASCII marker that begins the Facebook FBMD IPTC record.
    private static final byte[] FBMD_MARKER = "FBMD".getBytes(StandardCharsets.US_ASCII);

    private BraveImageMetadataStripperTestUtils() {
    }

    /**
     * The original fixture file on the on-device test data root.
     */
    public static File getTestImageFile() {
        return new File(UrlUtils.getIsolatedTestFilePath(TEST_DATA_DIR + TEST_IMAGE_FILE_NAME));
    }

    /**
     * Reads the original fixture bytes from the on-device test data root.
     */
    public static byte[] readOriginalImageBytes() throws IOException {
        return readAllBytes(getTestImageFile());
    }

    /**
     * Whether the given byte |data| array contains the Facebook FBMD IPTC marker.
     */
    public static boolean containsFbmd(byte[] data) {
        outer:
        for (int i = 0; i + FBMD_MARKER.length <= data.length; i++) {
            for (int j = 0; j < FBMD_MARKER.length; j++) {
                if (data[i + j] != FBMD_MARKER[j]) {
                    continue outer;
                }
            }
            return true;
        }
        return false;
    }

    /**
     * Converts the |file| to an array of bytes.
     */
    public static byte[] readAllBytes(File file) throws IOException {
        try (FileInputStream in = new FileInputStream(file);
             ByteArrayOutputStream out = new ByteArrayOutputStream()) {
            byte[] buffer = new byte[4096];
            int read;
            while ((read = in.read(buffer)) != -1) {
                out.write(buffer, 0, read);
            }
            return out.toByteArray();
        }
    }
}

/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.settings;

import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;

import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;

import org.chromium.base.Log;
import org.chromium.base.supplier.MonotonicObservableSupplier;
import org.chromium.base.supplier.ObservableSuppliers;
import org.chromium.base.supplier.SettableMonotonicObservableSupplier;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.ntp_background_images.NTPBackgroundImagesBridge;
import org.chromium.chrome.browser.ntp_background_images.NTPBackgroundImagesBridge.BackgroundType;
import org.chromium.components.browser_ui.settings.SettingsUtils;
import org.chromium.ui.widget.Toast;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * The "Customize background images" screen: pick Brave backgrounds, upload an image, or go to the
 * solid color picker.
 */
@NullMarked
public class CustomizeBackgroundImagesPreferences extends BravePreferenceFragment {
    private static final String TAG = "CustomizeBgImages";

    private static final String PREF_BRAVE_BACKGROUNDS = "brave_backgrounds";
    private static final String PREF_UPLOAD_AN_IMAGE = "upload_an_image";
    private static final String PREF_SOLID_COLORS = "solid_colors";

    private final SettableMonotonicObservableSupplier<String> mPageTitle =
            ObservableSuppliers.createMonotonic();

    private BraveSelectableRowPreference mBraveBackgroundsPref;
    private BraveSelectableRowPreference mUploadPref;
    private BraveSelectableRowPreference mSolidColorsPref;
    private NTPBackgroundImagesBridge mBridge;
    private ActivityResultLauncher<String[]> mImagePickerLauncher;

    @Override
    public void onCreatePreferences(@Nullable Bundle savedInstanceState, String rootKey) {
        SettingsUtils.addPreferencesFromResource(
                this, R.xml.customize_background_images_preferences);
        mPageTitle.set(getString(R.string.customize_background_images));

        mBridge = NTPBackgroundImagesBridge.getInstance(getProfile());

        mImagePickerLauncher =
                registerForActivityResult(
                        new ActivityResultContracts.OpenDocument(), this::onImagePicked);

        mBraveBackgroundsPref = findPreference(PREF_BRAVE_BACKGROUNDS);
        if (mBraveBackgroundsPref != null) {
            mBraveBackgroundsPref.setOnPreferenceClickListener(
                    preference -> {
                        mBridge.selectBraveBackground();
                        updateSelectionState();
                        return true;
                    });
        }

        mUploadPref = findPreference(PREF_UPLOAD_AN_IMAGE);
        if (mUploadPref != null) {
            // Always opens the picker, whether or not a custom image is already selected - the
            // radio widget here only reflects current state, it isn't a toggle.
            mUploadPref.setOnPreferenceClickListener(
                    preference -> {
                        mImagePickerLauncher.launch(new String[] {"image/*"});
                        return true;
                    });
        }

        mSolidColorsPref = findPreference(PREF_SOLID_COLORS);
    }

    @Override
    public void onResume() {
        super.onResume();
        updateSelectionState();
    }

    private void updateSelectionState() {
        boolean isBrave = mBridge.getSelectedBackgroundType() == BackgroundType.BRAVE;
        if (mBraveBackgroundsPref != null) {
            mBraveBackgroundsPref.setChecked(isBrave);
        }

        if (mUploadPref != null) {
            boolean isCustomImage =
                    mBridge.getSelectedBackgroundType() == BackgroundType.CUSTOM_IMAGE;
            mUploadPref.setChecked(isCustomImage);
        }

        if (mSolidColorsPref != null) {
            boolean isColor = mBridge.getSelectedBackgroundType() == BackgroundType.COLOR;
            mSolidColorsPref.setChecked(isColor);
            String color = isColor ? mBridge.getSelectedColor() : "";
            if (!color.isEmpty()) {
                GradientDrawable swatch = new GradientDrawable();
                swatch.setShape(GradientDrawable.OVAL);
                swatch.setSize(dpToPx(24), dpToPx(24));
                try {
                    swatch.setColor(Color.parseColor(color));
                    mSolidColorsPref.setIcon(swatch);
                } catch (IllegalArgumentException exc) {
                    Log.e(TAG, "updateSelectionState: invalid color " + color, exc);
                    mSolidColorsPref.setIcon(null);
                }
            } else {
                mSolidColorsPref.setIcon(null);
            }
        }
    }

    private int dpToPx(int dp) {
        return Math.round(dp * getResources().getDisplayMetrics().density);
    }

    private void onImagePicked(@Nullable Uri uri) {
        if (uri == null) return;

        File tempFile = copyToTempFile(uri);
        if (tempFile == null) {
            showUploadFailedToast();
            return;
        }

        mBridge.saveAndSelectCustomImage(
                tempFile.getAbsolutePath(),
                (Boolean success) -> {
                    tempFile.delete();
                    if (!Boolean.TRUE.equals(success)) {
                        showUploadFailedToast();
                        return;
                    }
                    updateSelectionState();
                });
    }

    private void showUploadFailedToast() {
        if (getActivity() == null) return;
        Toast.makeText(
                        getActivity(),
                        R.string.custom_background_image_upload_failed,
                        Toast.LENGTH_SHORT)
                .show();
    }

    // Copies the picked content:// Uri into a local cache file: native code works with real
    // file paths, not content Uris.
    private @Nullable File copyToTempFile(Uri uri) {
        if (getActivity() == null) return null;
        File tempFile =
                new File(
                        getActivity().getCacheDir(),
                        "ntp_custom_background_" + System.currentTimeMillis());
        try (InputStream input = getActivity().getContentResolver().openInputStream(uri);
                OutputStream output = new FileOutputStream(tempFile)) {
            if (input == null) return null;
            byte[] buffer = new byte[16 * 1024];
            int read;
            while ((read = input.read(buffer)) != -1) {
                output.write(buffer, 0, read);
            }
            return tempFile;
        } catch (IOException exc) {
            Log.e(TAG, "copyToTempFile", exc);
            return null;
        }
    }

    @Override
    public MonotonicObservableSupplier<String> getPageTitle() {
        return mPageTitle;
    }
}

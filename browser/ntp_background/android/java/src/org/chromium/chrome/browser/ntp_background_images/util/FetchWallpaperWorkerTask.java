/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp_background_images.util;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.net.Uri;
import android.util.Pair;

import org.chromium.base.ContextUtils;
import org.chromium.base.Log;
import org.chromium.base.ThreadUtils;
import org.chromium.base.task.AsyncTask;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.ntp_background_images.model.NTPImage;
import org.chromium.chrome.browser.ntp_background_images.model.Wallpaper;

import java.io.IOException;
import java.io.InputStream;

@NullMarked
public class FetchWallpaperWorkerTask extends AsyncTask<Pair<@Nullable Bitmap, @Nullable Bitmap>> {
    private static final String TAG = "FetchWallpaperTask";

    public interface WallpaperRetrievedCallback {
        void bgWallpaperRetrieved(Bitmap bgWallpaper);

        void logoRetrieved(Wallpaper wallpaper, Bitmap logoWallpaper);
    }

    private final Context mContext;
    private final NTPImage mNTPImage;
    private final int mLayoutWidth;
    private final int mLayoutHeight;

    // The callback to use to communicate the results.
    private final WallpaperRetrievedCallback mCallback;

    public FetchWallpaperWorkerTask(
            NTPImage ntpImage,
            int layoutWidth,
            int layoutHeight,
            WallpaperRetrievedCallback callback) {
        mNTPImage = ntpImage;
        mLayoutWidth = layoutWidth;
        mLayoutHeight = layoutHeight;
        mCallback = callback;
        mContext = ContextUtils.getApplicationContext();
    }

    @Override
    protected Pair<@Nullable Bitmap, @Nullable Bitmap> doInBackground() {
        @Nullable Bitmap logoBitmap = null;
        if (mNTPImage instanceof Wallpaper) {
            Wallpaper mWallpaper = (Wallpaper) mNTPImage;
            if (mWallpaper.getLogoPath() != null) {
                InputStream inputStream = null;
                try {
                    Uri logoFileUri = Uri.parse("file://" + mWallpaper.getLogoPath());
                    inputStream = mContext.getContentResolver().openInputStream(logoFileUri);
                    logoBitmap = BitmapFactory.decodeStream(inputStream);
                    if (inputStream != null) inputStream.close();
                } catch (IOException exc) {
                    Log.e(TAG, "doInBackground: IOException", exc);
                } catch (IllegalArgumentException exc) {
                    Log.e(TAG, "doInBackground: IllegalArgumentException", exc);
                } finally {
                    try {
                        if (inputStream != null) {
                            inputStream.close();
                        }
                    } catch (IOException exception) {
                        Log.e(TAG, "doInBackground: IOException while closing", exception);
                    }
                }
            }
        }

        return new Pair<@Nullable Bitmap, @Nullable Bitmap>(
                NTPImageUtil.getWallpaperBitmap(mNTPImage, mLayoutWidth, mLayoutHeight),
                logoBitmap);
    }

    @Override
    protected void onPostExecute(Pair<@Nullable Bitmap, @Nullable Bitmap> wallpapers) {
        assert ThreadUtils.runningOnUiThread();

        if (isCancelled()) return;

        if (wallpapers.first != null && !wallpapers.first.isRecycled()) {
            mCallback.bgWallpaperRetrieved(wallpapers.first);
        }

        if (wallpapers.second != null && !wallpapers.second.isRecycled()) {
            mCallback.logoRetrieved((Wallpaper) mNTPImage, wallpapers.second);
        }
    }
}

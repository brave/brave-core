/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.app_icon;

import android.content.ComponentName;
import android.content.Context;
import android.content.pm.PackageManager;
import android.content.pm.PackageManager.ComponentEnabledSetting;
import android.os.Build;

import androidx.annotation.DrawableRes;
import androidx.annotation.RequiresApi;
import androidx.annotation.StringRes;
import androidx.annotation.VisibleForTesting;

import org.chromium.base.ContextUtils;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.ChromeTabbedActivity;

import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/**
 * Switches the launcher icon by enabling exactly one launcher activity alias. The alias state is
 * the source of truth, so no pref is stored.
 */
@NullMarked
public class BraveAppIconManager {
    @VisibleForTesting static final String ALIAS_PREFIX = "org.chromium.chrome.browser.";

    /**
     * Launcher icons in display order, each backed by an activity alias of ChromeTabbedActivity.
     * Brave's aliases are declared in brave/android/java/AndroidManifest.xml. Never rename or
     * remove an alias: Android keeps the user's choice as component state, and .Main stays
     * disabled, so users who chose a missing alias would be left without a launcher entry.
     *
     * <p>Each icon's artwork is three adaptive icon layers in brave-res/drawable-{mdpi, hdpi,
     * xhdpi, xxhdpi, xxxhdpi}/, at 108, 162, 216, 324 and 432 px square:
     *
     * <ul>
     *   <li>app_icon_NAME_background.webp: opaque and full bleed. Launchers show at most the
     *       central 72dp and may move the layers, so the whole canvas must be filled.
     *   <li>app_icon_NAME_foreground.webp: the artwork on a transparent canvas, kept inside the
     *       central 66dp circle, which every launcher shape shows.
     *   <li>app_icon_NAME_monochrome.webp: a single-color glyph on a transparent canvas, inside the
     *       central 66dp circle, that launchers tint for themed icons.
     * </ul>
     *
     * <p>ic_launcher_NAME.xml combines the layers.
     */
    public enum AppIcon {
        DEFAULT(
                ChromeTabbedActivity.MAIN_LAUNCHER_ACTIVITY_NAME,
                R.string.app_icon_default,
                R.drawable.ic_launcher),
        THREE_D(
                ALIAS_PREFIX + "ThreeDLauncherAlias",
                R.string.app_icon_3d,
                R.drawable.ic_launcher_3d),
        EIGHTIES(
                ALIAS_PREFIX + "EightiesLauncherAlias",
                R.string.app_icon_80s,
                R.drawable.ic_launcher_80s),
        AQUA(
                ALIAS_PREFIX + "AquaLauncherAlias",
                R.string.app_icon_aqua,
                R.drawable.ic_launcher_aqua),
        BAT(ALIAS_PREFIX + "BatLauncherAlias", R.string.app_icon_bat, R.drawable.ic_launcher_bat),
        HOLO(
                ALIAS_PREFIX + "HoloLauncherAlias",
                R.string.app_icon_holo,
                R.drawable.ic_launcher_holo),
        NEON(
                ALIAS_PREFIX + "NeonLauncherAlias",
                R.string.app_icon_neon,
                R.drawable.ic_launcher_neon),
        NETSCAPE(
                ALIAS_PREFIX + "NetscapeLauncherAlias",
                R.string.app_icon_netscape,
                R.drawable.ic_launcher_netscape),
        ORIGIN_LIGHT(
                ALIAS_PREFIX + "OriginLightLauncherAlias",
                R.string.app_icon_origin_light,
                R.drawable.ic_launcher_origin_light),
        ORIGIN_DARK(
                ALIAS_PREFIX + "OriginDarkLauncherAlias",
                R.string.app_icon_origin_dark,
                R.drawable.ic_launcher_origin_dark),
        SUPERNOVA(
                ALIAS_PREFIX + "SupernovaLauncherAlias",
                R.string.app_icon_supernova,
                R.drawable.ic_launcher_supernova),
        TERMINAL(
                ALIAS_PREFIX + "TerminalLauncherAlias",
                R.string.app_icon_terminal,
                R.drawable.ic_launcher_terminal),
        WINDOWS(
                ALIAS_PREFIX + "WindowsLauncherAlias",
                R.string.app_icon_windows,
                R.drawable.ic_launcher_windows);

        private final String mAlias;
        private final @StringRes int mLabel;
        private final @DrawableRes int mIcon;

        AppIcon(String alias, @StringRes int label, @DrawableRes int icon) {
            mAlias = alias;
            mLabel = label;
            mIcon = icon;
        }

        @VisibleForTesting
        String getAlias() {
            return mAlias;
        }

        public @StringRes int getLabel() {
            return mLabel;
        }

        public @DrawableRes int getIcon() {
            return mIcon;
        }
    }

    /** Launcher aliases Brave adds that open ChromeTabbedActivity. */
    private static final Set<String> LAUNCHER_ALIASES = createLauncherAliases();

    private static Set<String> createLauncherAliases() {
        Set<String> aliases = new HashSet<>();
        for (AppIcon icon : AppIcon.values()) {
            if (icon != AppIcon.DEFAULT) aliases.add(icon.mAlias);
        }
        return Collections.unmodifiableSet(aliases);
    }

    public static AppIcon getIcon() {
        for (AppIcon icon : AppIcon.values()) {
            if (icon != AppIcon.DEFAULT
                    && getState(icon.mAlias) == PackageManager.COMPONENT_ENABLED_STATE_ENABLED) {
                return icon;
            }
        }
        return AppIcon.DEFAULT;
    }

    /**
     * Returns whether {@code icon} is the launcher entry in use. Unlike {@code getIcon() == icon},
     * this is false for DEFAULT when .Main is disabled and no Brave alias is enabled, so choosing
     * DEFAULT can restore a launcher entry.
     */
    public static boolean isApplied(AppIcon icon) {
        if (getIcon() != icon) return false;
        return icon != AppIcon.DEFAULT
                || getState(icon.mAlias) != PackageManager.COMPONENT_ENABLED_STATE_DISABLED;
    }

    public static void setIcon(AppIcon icon) {
        if (Build.VERSION.SDK_INT >= 33) {
            setIconApi33(icon);
        } else {
            setIconLegacy(icon);
        }
    }

    /**
     * Applies every alias change in one atomic update, so no reader sees two launcher entries or
     * none, and an interrupted switch cannot leave a partial state.
     */
    @RequiresApi(33)
    private static void setIconApi33(AppIcon icon) {
        Context context = ContextUtils.getApplicationContext();
        List<ComponentEnabledSetting> settings = new ArrayList<>();
        for (AppIcon each : AppIcon.values()) {
            settings.add(
                    new ComponentEnabledSetting(
                            new ComponentName(context, each.mAlias),
                            getTargetState(each, icon),
                            PackageManager.DONT_KILL_APP));
        }
        context.getPackageManager().setComponentEnabledSettings(settings);
    }

    /**
     * Changes the aliases one at a time, enabling the new entry before disabling the others so the
     * app always has a launcher entry.
     */
    private static void setIconLegacy(AppIcon icon) {
        setState(icon.mAlias, getTargetState(icon, icon));
        for (AppIcon other : AppIcon.values()) {
            if (other == icon) continue;
            setState(other.mAlias, getTargetState(other, icon));
        }
    }

    /**
     * Returns the state of {@code icon}'s alias when {@code selected} is chosen. The upstream .Main
     * alias is enabled in the manifest and Brave's are not, so each alias is either at its manifest
     * default or overridden, and choosing DEFAULT restores the manifest state.
     */
    private static int getTargetState(AppIcon icon, AppIcon selected) {
        if (icon == AppIcon.DEFAULT) {
            return selected == AppIcon.DEFAULT
                    ? PackageManager.COMPONENT_ENABLED_STATE_DEFAULT
                    : PackageManager.COMPONENT_ENABLED_STATE_DISABLED;
        }
        return icon == selected
                ? PackageManager.COMPONENT_ENABLED_STATE_ENABLED
                : PackageManager.COMPONENT_ENABLED_STATE_DEFAULT;
    }

    /**
     * Returns whether {@code className} is a Brave launcher alias. Android reports a task's base
     * activity by the alias it was launched through, so upstream checks for the .Main alias must
     * accept these too.
     */
    public static boolean isBraveLauncherAlias(@Nullable String className) {
        return className != null && LAUNCHER_ALIASES.contains(className);
    }

    /** Returns {@code names} plus Brave's launcher aliases. */
    public static Set<String> withBraveLauncherAliases(Set<String> names) {
        Set<String> all = new HashSet<>(names);
        all.addAll(LAUNCHER_ALIASES);
        return Collections.unmodifiableSet(all);
    }

    private static int getState(String className) {
        Context context = ContextUtils.getApplicationContext();
        return context.getPackageManager()
                .getComponentEnabledSetting(new ComponentName(context, className));
    }

    private static void setState(String className, int state) {
        Context context = ContextUtils.getApplicationContext();
        context.getPackageManager()
                .setComponentEnabledSetting(
                        new ComponentName(context, className), state, PackageManager.DONT_KILL_APP);
    }
}

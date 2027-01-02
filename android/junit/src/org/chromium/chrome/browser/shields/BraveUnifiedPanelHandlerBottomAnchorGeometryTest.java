/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.shields;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.doReturn;
import static org.mockito.Mockito.mock;

import android.view.Gravity;

import org.junit.Test;
import org.junit.runner.RunWith;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.browser.browser_controls.BrowserControlsStateProvider.ControlsPosition;
import org.chromium.chrome.browser.fullscreen.BrowserControlsManager;
import org.chromium.chrome.browser.shields.BraveUnifiedPanelHandler.PanelGeometry;

/** Unit tests for the Shields panel's positioning math (brave/brave-browser#59894). */
@RunWith(BaseRobolectricTestRunner.class)
public class BraveUnifiedPanelHandlerBottomAnchorGeometryTest {
    private static final int ANCHOR_HEIGHT_PX = 100;
    private static final int WINDOW_TOP_PX = 50;
    private static final int WINDOW_BOTTOM_PX = 3000;

    // --- isToolbarAtBottom ---

    @Test
    public void testIsToolbarAtBottom_nullControls_isFalse() {
        assertFalse(BraveUnifiedPanelHandler.isToolbarAtBottom(null));
    }

    @Test
    public void testIsToolbarAtBottom_controlsPositionTop_isFalse() {
        BrowserControlsManager controls = mock(BrowserControlsManager.class);
        doReturn(ControlsPosition.TOP).when(controls).getControlsPosition();

        assertFalse(BraveUnifiedPanelHandler.isToolbarAtBottom(controls));
    }

    @Test
    public void testIsToolbarAtBottom_controlsPositionBottom_isTrue() {
        BrowserControlsManager controls = mock(BrowserControlsManager.class);
        doReturn(ControlsPosition.BOTTOM).when(controls).getControlsPosition();

        assertTrue(BraveUnifiedPanelHandler.isToolbarAtBottom(controls));
    }

    // --- computeMaxHeightPx ---

    @Test
    public void testComputeMaxHeightPx_toolbarOnTop_capsAgainstWindowBottom() {
        int shortWindow =
                BraveUnifiedPanelHandler.computeMaxHeightPx(
                        false, 0, ANCHOR_HEIGHT_PX, WINDOW_TOP_PX, 500, 1f);
        int tallWindow =
                BraveUnifiedPanelHandler.computeMaxHeightPx(
                        false, 0, ANCHOR_HEIGHT_PX, WINDOW_TOP_PX, 3000, 1f);

        assertTrue(tallWindow > shortWindow);
    }

    @Test
    public void testComputeMaxHeightPx_toolbarAtBottom_grantsMoreRoomWhenFartherFromWindowTop() {
        int toolbarCloseToWindowTop =
                BraveUnifiedPanelHandler.computeMaxHeightPx(
                        true, 200, ANCHOR_HEIGHT_PX, WINDOW_TOP_PX, WINDOW_BOTTOM_PX, 1f);
        int toolbarFarFromWindowTop =
                BraveUnifiedPanelHandler.computeMaxHeightPx(
                        true, 2000, ANCHOR_HEIGHT_PX, WINDOW_TOP_PX, WINDOW_BOTTOM_PX, 1f);

        assertTrue(toolbarFarFromWindowTop > toolbarCloseToWindowTop);
    }

    @Test
    public void testComputeMaxHeightPx_toolbarAtBottom_neverNeedsTopAboveWindowTop() {
        // The panel's worst-case required top (panelBottom - maxHeightPx) must never land above
        // windowTop, across positions and densities, or Android clamps the window's top down to
        // windowTop while keeping the full height, pushing the panel into the toolbar.
        for (int anchorTop : new int[] {100, 500, 2200, 5000}) {
            for (float density : new float[] {1f, 1.5f, 2.625f, 3f, 4f}) {
                int maxHeightPx =
                        BraveUnifiedPanelHandler.computeMaxHeightPx(
                                true,
                                anchorTop,
                                ANCHOR_HEIGHT_PX,
                                WINDOW_TOP_PX,
                                WINDOW_BOTTOM_PX,
                                density);

                // panelBottom re-derived via computePanelGeometry's own output (y +
                // measuredHeightPx) rather than duplicating PANEL_OVERLAP_OFFSET_DP here.
                int measuredHeightPx = 123; // Arbitrary; panelBottom doesn't depend on it.
                PanelGeometry geometry =
                        BraveUnifiedPanelHandler.computePanelGeometry(
                                true,
                                anchorTop,
                                ANCHOR_HEIGHT_PX,
                                WINDOW_TOP_PX,
                                WINDOW_BOTTOM_PX,
                                measuredHeightPx,
                                density);
                int panelBottom = geometry.mY + measuredHeightPx;
                int worstCaseTop = panelBottom - maxHeightPx;

                assertTrue(
                        "worstCaseTop=" + worstCaseTop + " < windowTop for anchorTop=" + anchorTop,
                        worstCaseTop >= WINDOW_TOP_PX);
            }
        }
    }

    @Test
    public void testComputeMaxHeightPx_splitScreenWindow_capsToActualAvailableSpace() {
        // A constrained split-screen window: only 400px between windowTop and the toolbar.
        int maxHeightPx =
                BraveUnifiedPanelHandler.computeMaxHeightPx(
                        true, 2200, ANCHOR_HEIGHT_PX, /* windowTop= */ 1800, WINDOW_BOTTOM_PX, 1f);

        assertTrue(maxHeightPx < 500);
    }

    // --- computePanelGeometry: toolbar on top ---

    @Test
    public void testComputePanelGeometry_toolbarOnTop_usesGravityTopEnd() {
        PanelGeometry geometry =
                BraveUnifiedPanelHandler.computePanelGeometry(
                        /* toolbarAtBottom= */ false,
                        /* anchorTop= */ 0,
                        ANCHOR_HEIGHT_PX,
                        WINDOW_TOP_PX,
                        WINDOW_BOTTOM_PX,
                        /* measuredHeightPx= */ 500,
                        /* density= */ 1f);

        assertEquals(Gravity.TOP | Gravity.END, geometry.mGravity);
    }

    @Test
    public void testComputePanelGeometry_toolbarOnTop_startsJustBelowToolbar() {
        int anchorTop = 0;
        PanelGeometry geometry =
                BraveUnifiedPanelHandler.computePanelGeometry(
                        /* toolbarAtBottom= */ false,
                        anchorTop,
                        ANCHOR_HEIGHT_PX,
                        WINDOW_TOP_PX,
                        WINDOW_BOTTOM_PX,
                        /* measuredHeightPx= */ 500,
                        /* density= */ 1f);

        int toolbarBottom = anchorTop + ANCHOR_HEIGHT_PX;
        assertTrue(geometry.mY < toolbarBottom && geometry.mY > anchorTop);
    }

    @Test
    public void testComputePanelGeometry_toolbarOnTop_measuredHeightIsIgnored() {
        // The panel grows downward, away from the toolbar, so it never needs re-pinning and its
        // position must not depend on how tall its content is.
        PanelGeometry shortContent =
                BraveUnifiedPanelHandler.computePanelGeometry(
                        false, 0, ANCHOR_HEIGHT_PX, WINDOW_TOP_PX, WINDOW_BOTTOM_PX, 100, 1f);
        PanelGeometry tallContent =
                BraveUnifiedPanelHandler.computePanelGeometry(
                        false, 0, ANCHOR_HEIGHT_PX, WINDOW_TOP_PX, WINDOW_BOTTOM_PX, 2000, 1f);

        assertEquals(shortContent.mY, tallContent.mY);
    }

    // --- computePanelGeometry: toolbar at the bottom ---

    @Test
    public void testComputePanelGeometry_toolbarAtBottom_usesGravityTopCenter() {
        // Not Gravity.BOTTOM: its resolved position depends on the device's navigation bar mode
        // (3-button vs. gesture) in a way no single formula could account for, so the panel is
        // positioned directly via Gravity.TOP instead.
        PanelGeometry geometry =
                BraveUnifiedPanelHandler.computePanelGeometry(
                        /* toolbarAtBottom= */ true,
                        /* anchorTop= */ 2200,
                        ANCHOR_HEIGHT_PX,
                        WINDOW_TOP_PX,
                        WINDOW_BOTTOM_PX,
                        /* measuredHeightPx= */ 500,
                        /* density= */ 1f);

        assertEquals(Gravity.TOP | Gravity.CENTER_HORIZONTAL, geometry.mGravity);
    }

    @Test
    public void testComputePanelGeometry_toolbarAtBottom_pinsBottomEdgeAsContentGrows() {
        // The actual fix: whatever the content's measured height is, the panel's bottom edge
        // (y + measuredHeightPx) must stay pinned at the same spot just above the toolbar, so
        // growing content (e.g. expanding "Advanced controls") moves the top edge up rather than
        // pushing the bottom edge down into the toolbar.
        int anchorTop = 2200;
        float density = 2.625f;
        PanelGeometry shortContent =
                BraveUnifiedPanelHandler.computePanelGeometry(
                        true,
                        anchorTop,
                        ANCHOR_HEIGHT_PX,
                        WINDOW_TOP_PX,
                        WINDOW_BOTTOM_PX,
                        857,
                        density);
        PanelGeometry tallContent =
                BraveUnifiedPanelHandler.computePanelGeometry(
                        true,
                        anchorTop,
                        ANCHOR_HEIGHT_PX,
                        WINDOW_TOP_PX,
                        WINDOW_BOTTOM_PX,
                        1900,
                        density);

        assertEquals(shortContent.mY + 857, tallContent.mY + 1900);
        assertTrue(tallContent.mY < shortContent.mY);
    }

    @Test
    public void testComputePanelGeometry_toolbarAtBottom_windowBottomIsIgnored() {
        // Unlike the old Gravity.BOTTOM-based formula, position no longer depends on
        // windowBottom at all -- that dependency was the actual source of the 3-button-nav bug.
        PanelGeometry geometry1 =
                BraveUnifiedPanelHandler.computePanelGeometry(
                        true, 2200, ANCHOR_HEIGHT_PX, WINDOW_TOP_PX, 2347, 500, 2.625f);
        PanelGeometry geometry2 =
                BraveUnifiedPanelHandler.computePanelGeometry(
                        true, 2200, ANCHOR_HEIGHT_PX, WINDOW_TOP_PX, 2200, 500, 2.625f);

        assertEquals(geometry1.mY, geometry2.mY);
    }
}

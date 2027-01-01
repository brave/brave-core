/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.crypto_wallet.permission;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import android.content.Context;
import android.view.ContextThemeWrapper;
import android.widget.FrameLayout;

import androidx.test.core.app.ApplicationProvider;

import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.brave_wallet.mojom.AccountId;
import org.chromium.brave_wallet.mojom.AccountInfo;
import org.chromium.brave_wallet.mojom.CoinType;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.crypto_wallet.permission.BravePermissionAccountSelectionAdapter.ViewHolder;

import java.util.ArrayList;
import java.util.List;

/**
 * Tests for {@link BravePermissionAccountSelectionAdapter}, asserting that the visibly checked
 * account always matches the one returned by {@code getCheckedAccount()} when rows get recycled.
 */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class BravePermissionAccountSelectionAdapterTest {
    private static final int A = 0;
    private static final int B = 1;
    private static final int C = 2;

    private FrameLayout mParent;
    private AccountInfo[] mAccounts;

    @Before
    public void setUp() {
        Context context =
                new ContextThemeWrapper(
                        ApplicationProvider.getApplicationContext(),
                        R.style.Theme_BrowserUI_DayNight);
        mParent = new FrameLayout(context);
        mAccounts =
                new AccountInfo[] {
                    createAccount("0xaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"),
                    createAccount("0xbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"),
                    createAccount("0xcccccccccccccccccccccccccccccccccccccccc")
                };
    }

    @Test
    public void recycledRowDoesNotCarryCheckedState() {
        BravePermissionAccountSelectionAdapter adapter = createAdapter();
        ViewHolder holder = adapter.onCreateViewHolder(mParent, 0);
        assertNull(adapter.getCheckedAccount());

        adapter.bindViewHolder(holder, A);
        holder.accountRadioButton.setChecked(true);
        assertCheckedAccount(adapter, A);

        // Scrolling recycles the row of account A for account B.
        adapter.bindViewHolder(holder, B);
        assertFalse(holder.accountRadioButton.isChecked());
        assertCheckedAccount(adapter, A);

        // Selecting B replaces A.
        holder.accountRadioButton.setChecked(true);
        assertCheckedAccount(adapter, B);

        adapter.bindViewHolder(holder, C);
        assertFalse(holder.accountRadioButton.isChecked());
        assertCheckedAccount(adapter, B);

        // Scrolling back shows B still checked.
        adapter.bindViewHolder(holder, B);
        assertTrue(holder.accountRadioButton.isChecked());
        assertCheckedAccount(adapter, B);
    }

    @Test
    public void offScreenSelectionIsReplaced() {
        BravePermissionAccountSelectionAdapter adapter = createAdapter();
        ViewHolder holderA = adapter.onCreateViewHolder(mParent, 0);
        ViewHolder holderB = adapter.onCreateViewHolder(mParent, 0);

        adapter.bindViewHolder(holderA, A);
        holderA.accountRadioButton.setChecked(true);
        assertCheckedAccount(adapter, A);

        // The row of account A is never rebound, as if it were scrolled off screen.
        adapter.bindViewHolder(holderB, B);
        assertFalse(holderB.accountRadioButton.isChecked());
        holderB.accountRadioButton.setChecked(true);
        assertCheckedAccount(adapter, B);

        // Recycling the row of account B for account A shows it as not selected.
        adapter.bindViewHolder(holderB, A);
        assertFalse(holderB.accountRadioButton.isChecked());
        assertCheckedAccount(adapter, B);
    }

    @Test
    public void listenerIsNotifiedOnlyWhenSelectionChanges() {
        List<AccountInfo> selected = new ArrayList<>();
        BravePermissionAccountSelectionAdapter adapter =
                new BravePermissionAccountSelectionAdapter(mAccounts, selected::add);
        ViewHolder holder = adapter.onCreateViewHolder(mParent, 0);

        adapter.bindViewHolder(holder, A);
        assertTrue(selected.isEmpty());
        holder.accountRadioButton.setChecked(true);
        assertEquals(List.of(mAccounts[A]), selected);

        // Rebinding rows, even to the selected account, is not a selection.
        adapter.bindViewHolder(holder, B);
        adapter.bindViewHolder(holder, A);
        assertEquals(List.of(mAccounts[A]), selected);

        adapter.bindViewHolder(holder, B);
        holder.accountRadioButton.setChecked(true);
        assertEquals(List.of(mAccounts[A], mAccounts[B]), selected);
    }

    @Test
    public void setAccounts_clearsSelection() {
        BravePermissionAccountSelectionAdapter adapter = createAdapter();
        ViewHolder holder = adapter.onCreateViewHolder(mParent, 0);
        adapter.bindViewHolder(holder, A);
        holder.accountRadioButton.setChecked(true);

        adapter.setAccounts(mAccounts);
        assertNull(adapter.getCheckedAccount());
        adapter.bindViewHolder(holder, A);
        assertFalse(holder.accountRadioButton.isChecked());
    }

    private BravePermissionAccountSelectionAdapter createAdapter() {
        return new BravePermissionAccountSelectionAdapter(mAccounts, null);
    }

    private void assertCheckedAccount(
            BravePermissionAccountSelectionAdapter adapter, int expectedPosition) {
        assertEquals(mAccounts[expectedPosition], adapter.getCheckedAccount());
    }

    private static AccountInfo createAccount(String address) {
        AccountId accountId = new AccountId();
        accountId.coin = CoinType.ETH;
        accountId.address = address;
        accountId.uniqueKey = "unique_key_" + address;
        AccountInfo accountInfo = new AccountInfo();
        accountInfo.accountId = accountId;
        accountInfo.address = address;
        accountInfo.name = "Account " + address.charAt(2);
        return accountInfo;
    }
}

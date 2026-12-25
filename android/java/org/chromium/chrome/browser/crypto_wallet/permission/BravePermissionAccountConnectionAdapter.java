/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.crypto_wallet.permission;

import static org.chromium.build.NullUtil.assertNonNull;

import android.annotation.SuppressLint;
import android.os.Handler;
import android.os.Looper;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ImageView;
import android.widget.TextView;

import androidx.recyclerview.widget.RecyclerView;

import org.chromium.brave_wallet.mojom.AccountInfo;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.crypto_wallet.util.Utils;

import java.util.HashSet;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * Shows for every account supported by a given DApp its relative permission, giving also the
 * ability to grant, or revoke it for that DApp.
 *
 * @see org.chromium.chrome.browser.crypto_wallet.fragments.dapps.ConnectAccountFragment
 */
@NullMarked
public class BravePermissionAccountConnectionAdapter
        extends RecyclerView.Adapter<BravePermissionAccountConnectionAdapter.ViewHolder> {
    private final ExecutorService mExecutor;
    private final Handler mHandler;
    private final PermissionListener mDelegate;
    private AccountInfo[] mAccountInfoArray;
    private @Nullable HashSet<AccountInfo> mAccountsWithPermissions;
    private @Nullable AccountInfo mSelectedAccount;

    public interface PermissionListener {
        @Nullable HashSet<AccountInfo> getAccountsWithPermissions();

        @Nullable AccountInfo getSelectedAccount();

        void connectAccount(final AccountInfo account);

        void disconnectAccount(final AccountInfo account);

        void switchAccount(final AccountInfo account);
    }

    public BravePermissionAccountConnectionAdapter(
            final AccountInfo[] accountInfo, final PermissionListener delegate) {
        mAccountInfoArray = accountInfo;
        mDelegate = delegate;
        mExecutor = Executors.newSingleThreadExecutor();
        mHandler = new Handler(Looper.getMainLooper());
    }

    /**
     * Replaces the accounts shown in the list and refreshes it.
     *
     * @param accountInfo accounts to show.
     */
    @SuppressLint("NotifyDataSetChanged")
    public void setAccounts(final AccountInfo[] accountInfo) {
        mAccountInfoArray = accountInfo;
        notifyDataSetChanged();
    }

    public void setAccountsWithPermissions(HashSet<AccountInfo> accountsWithPermissions) {
        mAccountsWithPermissions = accountsWithPermissions;
    }

    public void setSelectedAccount(@Nullable AccountInfo selectedAccount) {
        mSelectedAccount = selectedAccount;
    }

    @Override
    public ViewHolder onCreateViewHolder(ViewGroup parent, int viewType) {
        LayoutInflater inflater = LayoutInflater.from(parent.getContext());
        View view = inflater.inflate(R.layout.brave_wallet_accounts_list_item, parent, false);
        mAccountsWithPermissions = mDelegate.getAccountsWithPermissions();
        mSelectedAccount = mDelegate.getSelectedAccount();
        ViewHolder viewHolder = new ViewHolder(view);
        viewHolder.accountAction.setOnClickListener(v -> onAccountActionClicked(viewHolder));
        return viewHolder;
    }

    @Override
    public void onBindViewHolder(ViewHolder holder, final int position) {
        final AccountInfo accountInfo = mAccountInfoArray[position];
        holder.titleText.setText(accountInfo.name);
        holder.subTitleText.setText(Utils.getTruncatedAddress(accountInfo.address));
        Utils.setBlockiesBitmapResourceFromAccount(
                mExecutor, mHandler, holder.iconImg, accountInfo, true, false);

        int connectionButtonText;
        if (hasPermission(accountInfo.address)) {
            if (isConnected(accountInfo)) {
                connectionButtonText = R.string.fragment_connect_account_disconnect;
            } else {
                connectionButtonText = R.string.fragment_connect_account_switch;
            }
        } else {
            connectionButtonText = R.string.fragment_connect_account_connect;
        }
        holder.accountAction.setText(
                holder.accountAction.getContext().getResources().getString(connectionButtonText));
        holder.accountAction.setVisibility(View.VISIBLE);
    }

    private void onAccountActionClicked(ViewHolder holder) {
        final int position = holder.getBindingAdapterPosition();
        if (position == RecyclerView.NO_POSITION) {
            return;
        }
        final AccountInfo accountInfo = mAccountInfoArray[position];
        if (hasPermission(accountInfo.address)) {
            if (isConnected(accountInfo)) {
                mDelegate.disconnectAccount(accountInfo);
            } else {
                mDelegate.switchAccount(accountInfo);
            }
        } else {
            mDelegate.connectAccount(accountInfo);
        }
    }

    @Override
    public int getItemCount() {
        return mAccountInfoArray.length;
    }

    @Override
    public long getItemId(int position) {
        return position;
    }

    private boolean hasPermission(String address) {
        assertNonNull(mAccountsWithPermissions);
        for (AccountInfo accountWithPermission : mAccountsWithPermissions) {
            if (accountWithPermission.address.equals(address)) {
                return true;
            }
        }

        return false;
    }

    private boolean isConnected(AccountInfo accountInfo) {
        return mSelectedAccount != null && accountInfo.address.equals(mSelectedAccount.address);
    }

    public static class ViewHolder extends RecyclerView.ViewHolder {
        public ImageView iconImg;
        public TextView titleText;
        public TextView subTitleText;
        public TextView accountAction;

        public ViewHolder(View itemView) {
            super(itemView);
            this.iconImg = itemView.findViewById(R.id.icon);
            this.titleText = itemView.findViewById(R.id.title);
            this.subTitleText = itemView.findViewById(R.id.sub_title);
            this.accountAction = itemView.findViewById(R.id.account_action);
        }
    }
}

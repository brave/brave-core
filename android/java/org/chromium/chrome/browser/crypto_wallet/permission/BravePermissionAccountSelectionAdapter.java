/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.crypto_wallet.permission;

import android.annotation.SuppressLint;
import android.os.Handler;
import android.os.Looper;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ImageView;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.recyclerview.widget.RecyclerView;

import com.google.android.material.radiobutton.MaterialRadioButton;

import org.chromium.brave_wallet.mojom.AccountInfo;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.crypto_wallet.util.Utils;

import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * Lists accounts, of which only a single one can be selected to be connected to a DApp.
 *
 * @see BraveDappPermissionPromptDialog
 */
public class BravePermissionAccountSelectionAdapter
        extends RecyclerView.Adapter<BravePermissionAccountSelectionAdapter.ViewHolder> {
    private static final Object SELECTION_CHANGED_PAYLOAD = new Object();

    private final ExecutorService mExecutor;
    private final Handler mHandler;
    @Nullable private final AccountSelectedListener mAccountSelectedListener;
    @NonNull private AccountInfo[] mAccountInfoArray;
    // Unique key of the account the user checked. The selection is stored per account rather
    // than read from the radio buttons, because RecyclerView reuses the same view holder for
    // different accounts while scrolling.
    @Nullable private String mCheckedAccountKey;

    public interface AccountSelectedListener {
        void onAccountSelected(@NonNull final AccountInfo account);
    }

    public BravePermissionAccountSelectionAdapter(
            @NonNull final AccountInfo[] accountInfo,
            @Nullable final AccountSelectedListener accountSelectedListener) {
        mAccountInfoArray = accountInfo;
        mAccountSelectedListener = accountSelectedListener;
        mExecutor = Executors.newSingleThreadExecutor();
        mHandler = new Handler(Looper.getMainLooper());
    }

    /**
     * Replaces the accounts shown in the list. Any previous selection is cleared, as it may refer
     * to an account that is no longer present, and the list is refreshed.
     *
     * @param accountInfo accounts to show.
     */
    @SuppressLint("NotifyDataSetChanged")
    public void setAccounts(@NonNull final AccountInfo[] accountInfo) {
        mAccountInfoArray = accountInfo;
        mCheckedAccountKey = null;
        notifyDataSetChanged();
    }

    @Override
    @NonNull
    public ViewHolder onCreateViewHolder(@NonNull ViewGroup parent, int viewType) {
        LayoutInflater inflater = LayoutInflater.from(parent.getContext());
        View view = inflater.inflate(R.layout.brave_wallet_accounts_list_item, parent, false);
        ViewHolder viewHolder = new ViewHolder(view);
        viewHolder.itemView.setOnClickListener(v -> viewHolder.accountRadioButton.setChecked(true));
        viewHolder.accountRadioButton.setOnCheckedChangeListener(
                (buttonView, checked) -> onCheckedChanged(viewHolder, checked));
        return viewHolder;
    }

    @Override
    public void onBindViewHolder(@NonNull ViewHolder holder, final int position) {
        final AccountInfo accountInfo = mAccountInfoArray[position];
        holder.accountInfo = accountInfo;
        holder.titleText.setText(accountInfo.name);
        holder.subTitleText.setText(Utils.getTruncatedAddress(accountInfo.address));
        Utils.setBlockiesBitmapResourceFromAccount(
                mExecutor, mHandler, holder.iconImg, accountInfo, true, false);
        holder.accountRadioButton.setVisibility(View.VISIBLE);
        holder.accountRadioButton.setChecked(isChecked(accountInfo));
    }

    private int getCheckedPosition() {
        for (int i = 0; i < mAccountInfoArray.length; i++) {
            if (isChecked(mAccountInfoArray[i])) {
                return i;
            }
        }
        return RecyclerView.NO_POSITION;
    }

    private boolean isChecked(@NonNull final AccountInfo accountInfo) {
        return accountInfo.accountId.uniqueKey.equals(mCheckedAccountKey);
    }

    private void onCheckedChanged(@NonNull final ViewHolder holder, final boolean checked) {
        final AccountInfo accountInfo = holder.accountInfo;
        // A radio button is only unchecked by `onBindViewHolder` resetting it, so only a newly
        // checked account changes the selection. Nothing to do when it is already selected, which
        // is the case when `onBindViewHolder` updates the view for the account it now shows.
        if (!checked || accountInfo == null || isChecked(accountInfo)) {
            return;
        }
        // Rebind the previously selected row, which may be off screen.
        final int previousPosition = getCheckedPosition();
        mCheckedAccountKey = accountInfo.accountId.uniqueKey;
        if (previousPosition != RecyclerView.NO_POSITION) {
            // A payload makes RecyclerView rebind the same view holder in place,
            // preserving the radio button animation.
            notifyItemChanged(previousPosition, SELECTION_CHANGED_PAYLOAD);
        }
        if (mAccountSelectedListener != null) {
            mAccountSelectedListener.onAccountSelected(accountInfo);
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

    /** Returns the account the user selected, or {@code null} if none is selected yet. */
    @Nullable
    public AccountInfo getCheckedAccount() {
        final int position = getCheckedPosition();
        return position == RecyclerView.NO_POSITION ? null : mAccountInfoArray[position];
    }

    public static class ViewHolder extends RecyclerView.ViewHolder {
        public ImageView iconImg;
        public TextView titleText;
        public TextView subTitleText;
        public MaterialRadioButton accountRadioButton;
        // Account currently shown by this view holder, set on every bind.
        @Nullable public AccountInfo accountInfo;

        public ViewHolder(View itemView) {
            super(itemView);
            this.iconImg = itemView.findViewById(R.id.icon);
            this.titleText = itemView.findViewById(R.id.title);
            this.subTitleText = itemView.findViewById(R.id.sub_title);
            this.accountRadioButton = itemView.findViewById(R.id.account_radio_button);
        }
    }
}

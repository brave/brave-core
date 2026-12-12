// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// types
import { BraveWallet } from '../../../constants/types'
import {
  ACCOUNT_TAG_IDS,
  WalletApiEndpointBuilderParams,
} from '../api-base.slice'

// utils
import {
  getHasPendingRequests,
  handleEndpointError,
} from '../../../utils/api-utils'
import { getEntitiesListFromEntityState } from '../../../utils/entities.utils'
import { storeCurrentAndPreviousPanel } from '../../../utils/local-storage-utils'

export const sitePermissionEndpoints = ({
  mutation,
  query,
}: WalletApiEndpointBuilderParams) => {
  return {
    getActiveOriginConnectedAccountIds: query<BraveWallet.AccountId[], string>({
      queryFn: async (originSpec, { endpoint }, extraOptions, baseQuery) => {
        try {
          const { data: api, cache } = baseQuery(undefined)
          const { braveWalletService } = api

          const accountsRegistry = await cache.getAccountsRegistry()
          const accounts = getEntitiesListFromEntityState(accountsRegistry)

          // Get a list of accounts with permissions of the active origin
          const { accountsWithPermission } =
            await braveWalletService.hasPermission(
              originSpec,
              accounts.map((acc) => acc.accountId),
            )

          return {
            data: accountsWithPermission,
          }
        } catch (error) {
          return handleEndpointError(
            endpoint,
            'Failed to get account with permission for the active origin',
            error,
          )
        }
      },
      providesTags: ['ConnectedAccounts'],
    }),

    getIsPrivateWindow: query<boolean, void>({
      queryFn: async (_, { endpoint }, extraOptions, baseQuery) => {
        try {
          const { data: api } = baseQuery(undefined)
          const { braveWalletService } = api

          const { isPrivateWindow } = await braveWalletService.isPrivateWindow()

          return {
            data: isPrivateWindow,
          }
        } catch (error) {
          return handleEndpointError(
            endpoint,
            'Failed to get private window status',
            error,
          )
        }
      },
      providesTags: ['IsPrivateWindow'],
    }),

    getPendingPermissionRequest: query<
      BraveWallet.PendingPermissionRequest | null,
      void
    >({
      queryFn: async (arg, { endpoint }, extraOptions, baseQuery) => {
        try {
          const { data: api } = baseQuery(undefined)

          if (!api.panelHandler) {
            return {
              data: null,
            }
          }

          const { request } =
            await api.panelHandler.getPendingPermissionRequest()

          return {
            data: request,
          }
        } catch (error) {
          return handleEndpointError(
            endpoint,
            'Failed to get the pending permission request',
            error,
          )
        }
      },
      providesTags: ['PendingPermissionRequest'],
    }),

    connectToSite: mutation<
      true,
      {
        accountIdToConnect: BraveWallet.AccountId
        duration: BraveWallet.PermissionLifetimeOption
      }
    >({
      queryFn: async (arg, { endpoint }, extraOptions, baseQuery) => {
        try {
          const { data: api, cache } = baseQuery(undefined)
          const { panelHandler, keyringService } = api

          if (panelHandler) {
            panelHandler.connectToSite([arg.accountIdToConnect], arg.duration)
          }

          // Sync global selected dapp account to the one the user connected
          // with, so the Connections panel shows it when they open it later.
          await keyringService.setSelectedAccount(arg.accountIdToConnect)
          cache.clearSelectedAccount()

          const hasPendingRequests = await getHasPendingRequests()

          if (!hasPendingRequests && api.panelHandler) {
            api.panelHandler.closeUI()
          }

          return {
            data: true,
          }
        } catch (error) {
          return handleEndpointError(
            endpoint,
            `Failed to connect to site`,
            error,
          )
        }
      },
      invalidatesTags: [
        'ConnectedAccounts',
        'PendingPermissionRequest',
        { type: 'AccountInfos', id: ACCOUNT_TAG_IDS.SELECTED },
      ],
    }),

    cancelConnectToSite: mutation<true, void>({
      queryFn: async (arg, { endpoint }, extraOptions, baseQuery) => {
        try {
          const { data: api } = baseQuery(undefined)
          const { panelHandler } = api

          if (panelHandler) {
            storeCurrentAndPreviousPanel('main', undefined)
            panelHandler.cancelConnectToSite()

            const hasPendingRequests = await getHasPendingRequests()

            if (!hasPendingRequests) {
              api.panelHandler?.closeUI()
            }
          }

          return {
            data: true,
          }
        } catch (error) {
          return handleEndpointError(
            endpoint,
            `Failed to cancel site connection`,
            error,
          )
        }
      },
      invalidatesTags: ['ConnectedAccounts', 'PendingPermissionRequest'],
    }),

    requestSitePermission: mutation<true, BraveWallet.AccountId>({
      queryFn: async (accountId, { endpoint }, extraOptions, baseQuery) => {
        try {
          const { data: api, cache } = baseQuery(undefined)
          const { panelHandler, keyringService } = api

          if (panelHandler) {
            await panelHandler.requestPermission(accountId)
          }

          // Sync global selected dapp account to the one the user connected
          // with, so the Connections panel shows it when they open it later.
          await keyringService.setSelectedAccount(accountId)
          cache.clearSelectedAccount()

          return {
            data: true,
          }
        } catch (error) {
          return handleEndpointError(
            endpoint,
            `Failed to request account (${
              accountId //
            }) permission for the active origin`,
            error,
          )
        }
      },
      invalidatesTags: [
        'ConnectedAccounts',
        { type: 'AccountInfos', id: ACCOUNT_TAG_IDS.SELECTED },
      ],
    }),

    removeSitePermission: mutation<
      true,
      { accountId: BraveWallet.AccountId; originSpec: string }
    >({
      queryFn: async (
        { accountId, originSpec },
        { endpoint },
        extraOptions,
        baseQuery,
      ) => {
        try {
          const { data: api, cache } = baseQuery(undefined)
          const { braveWalletService } = api

          await braveWalletService.resetPermission(originSpec, accountId)

          // Backend updates the selected dapp account in prefs when
          // disconnecting (e.g. to the remaining connected account). Clear
          // our cache and invalidate so the UI re-fetches and shows it.
          cache.clearSelectedAccount()

          return {
            data: true,
          }
        } catch (error) {
          return handleEndpointError(
            endpoint,
            `Failed to remove account (${
              accountId //
            }) permission for the active origin`,
            error,
          )
        }
      },
      invalidatesTags: [
        'ConnectedAccounts',
        { type: 'AccountInfos', id: ACCOUNT_TAG_IDS.SELECTED },
      ],
    }),
  }
}

// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.
import {
  PolkadotBridgeReceiver,
  PolkadotBridgeUIHandler,
  PolkadotBridgeInterface,
  PolkadotDecodedPayload,
} from 'gen/brave/components/brave_wallet/common/polkadot_bridge.mojom.m.js'
import { PolkadotChainProperties } from 'gen/brave/components/brave_wallet/common/brave_wallet.mojom.m.js'

import { TypeRegistry, Metadata, GenericChainProperties } from '@polkadot/types'
import { allExtensions } from '@polkadot/types/extrinsic/signedExtensions'

import { bigIntToUint128 } from '../utils/polkadot-utils'

type HexString = `0x${string}`

export interface SignerPayloadJSON {
  address: string
  assetId?: HexString
  blockHash: HexString
  blockNumber: HexString
  era: HexString
  genesisHash: HexString
  metadataHash?: HexString
  method: string
  mode?: number
  nonce: HexString
  specVersion: HexString
  tip: HexString
  transactionVersion: HexString
  signedExtensions: string[]
  version: number
  withSignedTransaction?: boolean
}

const FAKE_SIGNATURE = new Uint8Array(1 /* 0x01 denotes sr25519 */ + 64).fill(1)

function buildMockExtrinsic(
  registry: TypeRegistry,
  payload: SignerPayloadJSON,
) {
  const extrinsic = registry.createType(
    'Extrinsic',
    { method: payload.method },
    { version: payload.version },
  )

  return extrinsic.addSignature(payload.address, FAKE_SIGNATURE, payload)
}

// The decoded form of what the signer signs over.
function buildExtrinsicPayload(
  registry: TypeRegistry,
  payload: SignerPayloadJSON,
) {
  return registry.createType('ExtrinsicPayload', payload, {
    version: payload.version,
  })
}

// Reads V15 rather than `asLatest`: polkadot-js's V15->V16 upgrade misspells the
// key as `implict`, so V16's `implicit` is always the default lookup id 0.
function applyExtensionTypes(registry: TypeRegistry, metadata: Metadata) {
  const identifiers = []
  const userExtensions: Record<string, any> = {}

  for (const { identifier, type, additionalSigned } of metadata.asV15.extrinsic
    .signedExtensions) {
    const name = identifier.toString()
    identifiers.push(name)

    if (!allExtensions[name]) {
      // An unknown extension's implicit data has nowhere to come from:
      // SignerPayloadJSON is a closed set of named fields and ExtrinsicPayload
      // decodes by field name, so a non-empty implicit would silently encode as
      // the type's default and the chain would reject the signature as BadProof.
      const implicit = registry.createType(
        registry.createLookupType(additionalSigned),
      )
      if (implicit.encodedLength > 0) {
        throw new Error(
          `signed extension '${name}' requires implicit data of type `
            + `${implicit.toRawType()}, which cannot be sourced from SignerPayloadJSON`,
        )
      }

      const typeName = registry.createLookupType(type)
      userExtensions[name] = { extrinsic: { [name]: typeName }, payload: {} }
    }
  }

  registry.setSignedExtensions(identifiers, userExtensions)
}

const setupPolkadotBridge = () => {
  const uiHandler = PolkadotBridgeUIHandler.getRemote()
  uiHandler.bindPolkadotBridge(receiver.$.bindNewPipeAndPassRemote())
}

class PolkadotBridge implements PolkadotBridgeInterface {
  async decode(
    metadataBytes: number[],
    chainProperties: PolkadotChainProperties,
    rawPayloadJson: string,
  ): Promise<{ decoded: PolkadotDecodedPayload | null; error: string | null }> {
    try {
      const payload: SignerPayloadJSON = JSON.parse(rawPayloadJson)
      const registry = new TypeRegistry()
      // Set before the metadata, as polkadot-js's own init does: these are what
      // `toHuman()` reads to spell an `AccountId` with the chain's ss58 prefix
      // and to denominate a `Balance` in the chain's token. Absent fields leave
      // polkadot-js's generic defaults (prefix 42, 12 decimals, "Unit") in
      // place, which is what the display fell back to before.
      registry.setChainProperties(
        new GenericChainProperties(registry, {
          ss58Format: chainProperties.ss58Format?.val,
          tokenDecimals: chainProperties.tokenDecimals,
          tokenSymbol: chainProperties.tokenSymbol,
        }),
      )

      const metadata = new Metadata(registry, new Uint8Array(metadataBytes))
      registry.setMetadata(metadata)
      applyExtensionTypes(registry, metadata)

      const call = registry.createType('Call', payload.method)
      const extrinsicPayload = buildExtrinsicPayload(registry, payload)

      // @polkadot/types has somewhat lenient parsing for method calls. As an
      // example it'll zero-pad Compact numbers whose binary representation is
      // short. By ensuring that the method passed to us by the dapp matches
      // what the library produces, we can catch potentially catastrophic
      // signature payloads as a short `balances.transferKeepAlive` can wind up
      // using transaction extension bytes as part of its representation.
      if (call.toHex() !== extrinsicPayload.method.toHex()) {
        throw new Error(
          `'method' is not a canonical encoding of ${call.section}.`
            + `${call.method}: it decodes to one encoding as ${call.toHex()}`,
        )
      }

      const extrinsic = buildMockExtrinsic(registry, payload)

      // `toU8a(true)` sets polkadot-js's bare flag, which encodes `method`
      // without its compact length prefix. That is what a signer signs, so
      // `toHex()` (which keeps the prefix) would produce a payload the chain
      // rejects as BadProof. It also leaves the SCALE-encoded call as the
      // payload's own prefix.
      const signaturePayload = Array.from(extrinsicPayload.toU8a(true))

      const asHuman = JSON.stringify(call.toHuman())
      const mockSignedExtrinsic = Array.from(extrinsic.toU8a())
      const tip = bigIntToUint128(extrinsicPayload.tip.toBigInt())

      return {
        decoded: {
          asHuman,
          mockSignedExtrinsic,
          signaturePayload,
          tip,
        },
        error: null,
      }
    } catch (e) {
      console.error('polkadot bridge decode failed', e)
      return {
        decoded: null,
        error:
          e instanceof Error
            ? `${e.name}: ${e.message}\n${e.stack ?? ''}`
            : String(e),
      }
    }
  }
}

const bridge = new PolkadotBridge()
const receiver = new PolkadotBridgeReceiver(bridge)

setupPolkadotBridge()

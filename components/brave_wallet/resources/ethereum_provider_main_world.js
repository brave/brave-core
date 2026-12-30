// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

/* global $Object, $Function, $Array, $JSON, braveEthereumConfig */

// window.ethereum in the page's main world. It holds no wallet capabilities:
// calls are posted as JSON strings to the provider in Brave's isolated world,
// which posts back responses, events and the state that the synchronous
// properties return. Everything the page could change is captured here,
// before any page script runs. The only page code that runs in here is what
// the page passes in: callbacks, event listeners, and the getters and Proxy
// traps of request arguments while they're copied.

import EventEmitter from 'events'

const kRequestKey = 'braveEthereumRequest'
const kUpdateKey = 'braveEthereumUpdate'
const kUpdatePrefix = '{"' + kUpdateKey + '":'
// Same as V8ValueConverter, which used to copy the arguments.
const kMaxCopyDepth = 100

// The send(method) signature is only valid for these methods.
const kSingleArgumentSendMethods = {
  __proto__: null,
  net_listening: true,
  net_peerCount: true,
  net_version: true,
  eth_chainId: true,
  eth_syncing: true,
  eth_coinbase: true,
  eth_mining: true,
  eth_hashrate: true,
  eth_accounts: true,
  eth_newBlockFilter: true,
  eth_newPendingTransactionFilter: true,
}

const win = window
const postMessage = win.postMessage
const addEventListener = win.addEventListener
const dispatchEvent = win.dispatchEvent
const getMessageData = $Object.getOwnPropertyDescriptor(
  MessageEvent.prototype,
  'data',
).get
const getMessageSource = $Object.getOwnPropertyDescriptor(
  MessageEvent.prototype,
  'source',
).get
const startsWith = String.prototype.startsWith
const PromiseConstructor = Promise
const CustomEventConstructor = CustomEvent
const TypeErrorConstructor = TypeError
const isFiniteNumber = Number.isFinite
const WeakSetConstructor = WeakSet
const weakSetHas = WeakSet.prototype.has
const weakSetAdd = WeakSet.prototype.add
const weakSetDelete = WeakSet.prototype.delete

const config = braveEthereumConfig
const channel = config.channel

const emitter = new EventEmitter()
const on = emitter.on
const emit = emitter.emit
const removeListener = emitter.removeListener
const removeAllListeners = emitter.removeAllListeners

const provider = {}
const state = {
  __proto__: null,
  revision: 0,
  chainId: '',
  networkVersion: undefined,
  selectedAddress: undefined,
  connected: false,
}
const pendingRequests = { __proto__: null }
let nextRequestId = 1

function isObject(value) {
  return (
    (typeof value === 'object' && value !== null) || typeof value === 'function'
  )
}

// Only for objects from $JSON.parse(), whose own properties are all data
// properties.
function getOwn(object, key) {
  return isObject(object) && $Object.hasOwnProperty(object, key)
    ? object[key]
    : undefined
}

// A list without Array.prototype, where $JSON.stringify() would find a
// toJSON() that the page added.
function asList(list) {
  return $Object.setPrototypeOf(list, null)
}

function throwInvalidArguments() {
  throw new TypeErrorConstructor('Invalid arguments')
}

// Returned for values that a copy leaves out, as JSON.stringify() does.
const kOmitted = $Object.freeze({ __proto__: null })

// Copies request arguments into plain data the way V8ValueConverter used to,
// so that pages can still pass objects with getters and Proxies, such as
// reactive state. Their getters and Proxy traps run here, which can only
// change the copy. A getter that throws gives null, and so does a cycle.
function copyArgument(value, depth, path) {
  if (depth >= kMaxCopyDepth) {
    return kOmitted
  }
  if (
    value === null
    || typeof value === 'boolean'
    || typeof value === 'string'
  ) {
    return value
  }
  if (typeof value === 'number') {
    return isFiniteNumber(value) ? value : kOmitted
  }
  // Leaves out undefined, functions, symbols and bigints.
  if (typeof value !== 'object') {
    return kOmitted
  }
  if ($Function.call(weakSetHas, path, value)) {
    return null
  }
  $Function.call(weakSetAdd, path, value)
  let isList
  try {
    isList = $Array.isArray(value)
  } catch (error) {
    isList = false
  }
  const copy = isList
    ? copyList(value, depth, path)
    : copyObject(value, depth, path)
  $Function.call(weakSetDelete, path, value)
  return copy
}

function copyList(list, depth, path) {
  let length
  try {
    length = list.length
  } catch (error) {
    length = 0
  }
  const copy = asList([])
  for (let i = 0; typeof length === 'number' && i < length; i++) {
    let item
    try {
      item = $Object.hasOwnProperty(list, i)
        ? copyArgument(list[i], depth + 1, path)
        : null
    } catch (error) {
      item = null
    }
    $Object.defineProperty(copy, i, {
      __proto__: null,
      value: item === kOmitted ? null : item,
      writable: true,
      enumerable: true,
      configurable: true,
    })
  }
  return copy
}

function copyObject(object, depth, path) {
  const copy = { __proto__: null }
  let keys
  try {
    keys = $Object.keys(object)
  } catch (error) {
    return copy
  }
  for (let i = 0; i < keys.length; i++) {
    const key = keys[i]
    let item
    try {
      item = copyArgument(object[key], depth + 1, path)
    } catch (error) {
      item = null
    }
    if (item !== kOmitted) {
      copy[key] = item
    }
  }
  return copy
}

// Throws if the value is left out.
function copyArguments(value) {
  const copy = copyArgument(value, 0, new WeakSetConstructor())
  if (copy === kOmitted) {
    throwInvalidArguments()
  }
  return copy
}

// `args` must already be copied.
function post(op, args, pendingRequest) {
  const id = nextRequestId++
  const message = $JSON.stringify({
    __proto__: null,
    [kRequestKey]: { __proto__: null, args, channel, id, op },
  })
  pendingRequests[id] = pendingRequest
  $Function.call(postMessage, win, message, '/')
}

function postWithPromise(op, args) {
  const pendingRequest = { __proto__: null }
  const promise = new PromiseConstructor(function (resolve, reject) {
    pendingRequest.resolve = resolve
    pendingRequest.reject = reject
  })
  try {
    post(op, args, pendingRequest)
  } catch (error) {
    pendingRequest.reject(error)
  }
  return promise
}

function postWithCallback(op, args, callback) {
  post(op, args, { __proto__: null, callback })
}

// Resolving a promise with an object looks up its then(), which the page can
// add to Object.prototype or Array.prototype.
function withoutInheritedThen(value) {
  if (isObject(value) && !$Object.hasOwnProperty(value, 'then')) {
    $Object.defineProperty(value, 'then', {
      __proto__: null,
      value: undefined,
      writable: true,
      enumerable: false,
      configurable: true,
    })
  }
  return value
}

function settle(pendingRequest, success, result) {
  if (pendingRequest.callback !== undefined) {
    $Function.call(
      pendingRequest.callback,
      {},
      success ? null : result,
      success ? result : null,
    )
  } else if (success) {
    pendingRequest.resolve(withoutInheritedThen(result))
  } else {
    pendingRequest.reject(result)
  }
}

function applyState(update) {
  const revision = getOwn(update, 'revision')
  if (typeof revision !== 'number' || revision <= state.revision) {
    return
  }
  const chainId = getOwn(update, 'chainId')
  const networkVersion = getOwn(update, 'networkVersion')
  const selectedAddress = getOwn(update, 'selectedAddress')
  state.revision = revision
  state.chainId = typeof chainId === 'string' ? chainId : ''
  state.networkVersion =
    typeof networkVersion === 'string' ? networkVersion : undefined
  state.selectedAddress =
    typeof selectedAddress === 'string' ? selectedAddress : undefined
  state.connected = getOwn(update, 'connected') === true
}

function announceProvider() {
  const event = new CustomEventConstructor('eip6963:announceProvider', {
    __proto__: null,
    bubbles: false,
    cancelable: false,
    composed: false,
    detail: $Object.freeze({
      info: $Object.freeze({
        icon: config.icon,
        name: config.name,
        rdns: 'com.brave.wallet',
        uuid: config.uuid,
      }),
      provider,
    }),
  })
  $Function.call(dispatchEvent, win, event)
}

// Updates are applied before the page sees the response or event they come
// with, so that the synchronous properties already match it.
function onMessage(event) {
  if ($Function.call(getMessageSource, event) !== win) {
    return
  }
  const data = $Function.call(getMessageData, event)
  if (
    typeof data !== 'string'
    || !$Function.call(startsWith, data, kUpdatePrefix)
  ) {
    return
  }
  let update
  try {
    update = getOwn($JSON.parse(data), kUpdateKey)
  } catch (error) {
    return
  }
  if (getOwn(update, 'channel') !== channel) {
    return
  }
  applyState(getOwn(update, 'state'))

  const kind = getOwn(update, 'kind')
  if (kind === 'response') {
    const id = getOwn(update, 'id')
    if (typeof id !== 'number') {
      return
    }
    const pendingRequest = pendingRequests[id]
    if (pendingRequest === undefined) {
      return
    }
    delete pendingRequests[id]
    settle(
      pendingRequest,
      getOwn(update, 'success') === true,
      getOwn(update, 'result'),
    )
  } else if (kind === 'event') {
    const name = getOwn(update, 'name')
    if (typeof name === 'string') {
      $Function.call(emit, provider, name, getOwn(update, 'args'))
    }
  } else if (kind === 'announce') {
    announceProvider()
  }
}

function request(args) {
  const copy = isObject(args)
    ? copyArgument(args, 0, new WeakSetConstructor())
    : kOmitted
  if (copy === kOmitted) {
    return undefined
  }
  return postWithPromise('request', asList([copy]))
}

function enable() {
  return postWithPromise('enable', asList([]))
}

// ethereum.sendAsync(payload: JsonRpcRequest, callback: JsonRpcCallback): void
function sendAsync(payload, callback) {
  if (arguments.length < 2 || typeof callback !== 'function') {
    throwInvalidArguments()
  }
  postWithCallback('sendAsync', asList([copyArguments(payload)]), callback)
}

// ethereum.send(payload: JsonRpcRequest, callback: JsonRpcCallback): void
// ethereum.send(method: string, params?: Array<unknown>):
//     Promise<JsonRpcResponse>
function send(methodOrPayload, paramsOrCallback) {
  if (arguments.length === 0) {
    throwInvalidArguments()
  }
  if (isObject(methodOrPayload)) {
    if (arguments.length < 2 || typeof paramsOrCallback !== 'function') {
      throwInvalidArguments()
    }
    postWithCallback(
      'sendAsync',
      asList([copyArguments(methodOrPayload)]),
      paramsOrCallback,
    )
    return undefined
  }
  if (typeof methodOrPayload !== 'string') {
    throwInvalidArguments()
  }
  if (arguments.length === 1) {
    if (kSingleArgumentSendMethods[methodOrPayload] !== true) {
      throwInvalidArguments()
    }
    return postWithPromise('send', asList([methodOrPayload, asList([])]))
  }
  if (!$Array.isArray(paramsOrCallback)) {
    throwInvalidArguments()
  }
  return postWithPromise(
    'send',
    asList([methodOrPayload, copyArguments(paramsOrCallback)]),
  )
}

function isConnected() {
  return state.connected
}

const metamask = {}
$Object.defineProperty(metamask, 'isUnlocked', {
  __proto__: null,
  value: function isUnlocked() {
    return postWithPromise('isUnlocked', asList([]))
  },
  writable: false,
  enumerable: true,
  configurable: true,
})

function getter(get) {
  return { __proto__: null, get, enumerable: true, configurable: true }
}

function method(value, writable) {
  return {
    __proto__: null,
    value,
    writable,
    enumerable: true,
    configurable: true,
  }
}

function eventMethod(value) {
  return {
    __proto__: null,
    value,
    writable: false,
    enumerable: false,
    configurable: true,
  }
}

$Object.defineProperties(provider, {
  __proto__: null,
  isBraveWallet: getter(function () {
    return true
  }),
  // Writable because of https://github.com/brave/brave-browser/issues/22213
  isMetaMask: method(true, true),
  _metamask: getter(function () {
    return metamask
  }),
  chainId: getter(function () {
    return state.chainId
  }),
  networkVersion: getter(function () {
    return state.networkVersion
  }),
  selectedAddress: getter(function () {
    return state.selectedAddress
  }),
  request: method(request, false),
  isConnected: method(isConnected, false),
  enable: method(enable, false),
  sendAsync: method(sendAsync, false),
  // Writable because of https://github.com/brave/brave-browser/issues/25078
  send: method(send, true),
  on: eventMethod(on),
  emit: eventMethod(emit),
  removeListener: eventMethod(removeListener),
  removeAllListeners: eventMethod(removeAllListeners),
})

function defineWindowProperty(name, writable) {
  if ($Object.hasOwnProperty(win, name)) {
    return
  }
  $Object.defineProperty(win, name, {
    __proto__: null,
    value: provider,
    writable,
    enumerable: true,
    configurable: writable,
  })
}

if (!$Object.hasOwnProperty(win, 'braveEthereum')) {
  defineWindowProperty('braveEthereum', false)
  if (config.installEthereum) {
    // By default extensions can overwrite window.ethereum, unless the user
    // chose Brave Wallet over them.
    defineWindowProperty('ethereum', config.allowOverwrite)
  }
  $Function.call(addEventListener, win, 'message', onMessage, true)
  $Function.call(
    addEventListener,
    win,
    'eip6963:requestProvider',
    announceProvider,
  )
}

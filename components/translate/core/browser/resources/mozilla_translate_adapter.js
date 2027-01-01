// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// translate_script.cc appends this to the Mozilla script
// (//brave/third_party/mozilla_translations) in one scope. It implements the
// TranslateService that translate.js drives, and the engine end of the
// Mozilla script's TranslationsPort on top of a backend.

/* eslint-disable no-undef */

// translate.js waits for completion. Pages with nothing to translate send no
// request, so report done after this long anyway.
const kFinishFallbackMs = 3000

// Remote backend: securityOrigin + /translate_a/t.
const kRemotePath = '/translate_a/t'
// Text requests are escaped and sent as HTML too, so one request fits all.
const kRemoteParams = { client: 'te', v: '1.0', format: 'html' }
// merge() matches elements by this attribute and copies text only, so no
// other attribute (e.g. a URL) needs to leave the page.
const kTagRegExp = /<([a-z][^\s/>]*)[^>]*?(\/?)>/gi
const kTranslationsIdRegExp = / data-moz-translations-id="[^"]*"/
const kHtmlEscapes = { '&': '&amp;', '<': '&lt;', '>': '&gt;' }

// Quirks of the translate.brave.com backend. Firefox needs none of this: it
// translates locally.
const remoteWorkarounds = {
  // innerHTML writes U+00A0 as &nbsp;, which the backend escapes to
  // &amp;nbsp;, so the page would show "&nbsp;". Send U+00A0 instead, and
  // repair replies whose source had one.
  nbsp: '\u00a0',
  nbspEntityRegExp: /&(nbsp|#160|#x0*a0);/gi,
  nbspInReplyRegExp: /&(amp;)?(nbsp|#160|#x0*a0);/gi,

  beforeSend(html) {
    return html.replace(this.nbspEntityRegExp, this.nbsp)
  },

  afterReceive(sourceText, translated) {
    const hadNbsp =
      sourceText.includes(this.nbsp)
      || sourceText.search(this.nbspEntityRegExp) >= 0
    return hadNbsp
      ? translated.replace(this.nbspInReplyRegExp, this.nbsp)
      : translated
  },

  // A reply for a single q may be unwrapped, and each item is "text" or
  // ["text", "detected lang"].
  unwrapReplies(payload) {
    return [payload].flat().map((item) => [item].flat()[0])
  },
}

// From TranslateService options: translate.js passes the translateApiKey
// that translate_script.cc defines.
let apiKey = ''

function toRemote({ sourceText, isHTML }) {
  if (!isHTML) {
    return sourceText.replace(/[&<>]/g, (c) => kHtmlEscapes[c])
  }
  return remoteWorkarounds.beforeSend(
    sourceText.replace(kTagRegExp, (tag, name, slash) => {
      const id = tag.match(kTranslationsIdRegExp)?.[0] ?? ''
      return `<${name}${id}${slash}>`
    }),
  )
}

function fromRemote({ sourceText, isHTML }, translated) {
  if (typeof translated !== 'string') {
    return null
  }
  translated = remoteWorkarounds.afterReceive(sourceText, translated)
  if (isHTML) {
    return translated
  }
  // Decodes the escaped reply. DOMParser documents are inert: no script runs
  // and nothing loads. <body> keeps leading whitespace.
  return new DOMParser().parseFromString('<body>' + translated, 'text/html')
    .body.textContent
}

// A backend translates a batch of requests ({sourceText, isHTML}) to one
// string per request, or null to leave the node as is. It also sets the
// Mozilla script's request throttle. Firefox's values suit one local engine
// (activeRequestThreshold: 1, requestsPerPriority: 2); a server wants few
// large requests instead.
const remoteBackend = {
  // The Mozilla script posts requests only while at most
  // activeRequestThreshold are in flight, and at most requestsPerPriority per
  // priority per scheduling cycle. No throttle: batch here instead.
  activeRequestThreshold: Infinity,
  requestsPerPriority: Infinity,
  // One POST carries the requests posted within batchDelayMs, up to
  // batchItems requests and batchBytes of POST body. A larger request (one
  // long paragraph) goes alone.
  batchDelayMs: 100,
  batchItems: 36,
  batchBytes: 3000,
  // A 5xx reply is retried once, after this long.
  retryDelayMs: 10000,

  // Bytes the request adds to the POST body: "q=<urlencoded>&".
  size(request) {
    return new URLSearchParams({ q: toRemote(request) }).toString().length + 1
  },

  async translate(batch, sourceLang, targetLang) {
    const url = new URL(kRemotePath, securityOrigin)
    url.search = new URLSearchParams({
      ...kRemoteParams,
      sl: sourceLang,
      tl: targetLang,
      ...(apiKey && { key: apiKey }),
    })
    const body = new URLSearchParams(batch.map((r) => ['q', toRemote(r)]))
    const post = () => fetch(url, { method: 'POST', credentials: 'omit', body })
    let response = await post()
    if (response.status >= 500) {
      await new Promise((resolve) => setTimeout(resolve, this.retryDelayMs))
      response = await post()
    }
    if (!response.ok) {
      throw new Error('HTTP ' + response.status)
    }
    const replies = remoteWorkarounds.unwrapReplies(await response.json())
    if (replies.length !== batch.length) {
      throw new Error('Unexpected batch size')
    }
    return batch.map((r, i) => fromRemote(r, replies[i]))
  },
}

const backend = remoteBackend

// Firefox globals the Mozilla script uses.
const AppConstants = {
  platform: /Android/.test(navigator.userAgent) ? 'android' : 'desktop',
}
const ChromeUtils = { now: () => performance.now(), addProfilerMarker() {} }
const Cu = { isInAutomation: false, isDeadWrapper: () => false }
const Services = {
  intl: {
    getScriptDirection(langTag) {
      try {
        return new Intl.Locale(langTag).getTextInfo().direction
      } catch {
        return 'ltr' // e.g. 'auto'.
      }
    },
  },
  profiler: { IsActive: () => false },
}
const lazy = {
  setTimeout: setTimeout.bind(globalThis),
  clearTimeout: clearTimeout.bind(globalThis),
  console: Object.assign(Object.create(console), { shouldLog: () => false }),
  TranslationsUtils: {
    // Same language and script, e.g. zh-CN matches zh-Hans, not zh-TW.
    langTagsMatch(lhs, rhs) {
      const normalize = (tag) => {
        const locale = new Intl.Locale(tag).maximize()
        return locale.language + '-' + locale.script
      }
      try {
        return !!lhs && !!rhs && normalize(lhs) === normalize(rhs)
      } catch {
        return false
      }
    },
  },
}
Object.defineProperties(Node.prototype, {
  documentGlobal: {
    get() {
      return (this.ownerDocument ?? this).defaultView
    },
  },
  flattenedTreeParentNode: {
    get() {
      return this.parentNode ?? (this instanceof ShadowRoot ? this.host : null)
    },
  },
})

// The engine end of one TranslationsPort. One port per TranslationsDocument;
// the Mozilla script ignores replies on old ports.
function createPort(sourceLang, targetLang, onBatchDone) {
  const { port1, port2 } = new MessageChannel()
  const reply = (translationId, targetText) =>
    port1.postMessage({
      type: 'TranslationsPort:TranslationResponse',
      translationId,
      targetText,
    })

  async function send(batch) {
    let translations = []
    try {
      translations = await backend.translate(batch, sourceLang, targetLang)
    } catch (error) {
      // Failed nodes stay untranslated and the error is not reported to
      // translate.js: its restore() would reload the page, while upstream
      // element.js reverts the page.
      console.error('Brave translate:', error)
    }
    // null leaves the node as is and is not cached.
    batch.forEach((r, i) => reply(r.translationId, translations[i] ?? null))
    onBatchDone()
  }

  let queue = []
  let queuedBytes = 0
  let flushTimer
  function flush() {
    clearTimeout(flushTimer)
    flushTimer = undefined
    send(queue)
    queue = []
    queuedBytes = 0
  }
  function enqueue(request) {
    const bytes = backend.size(request)
    if (bytes > backend.batchBytes) {
      // Cannot be split, so it goes alone and leaves the queue as is.
      send([request])
      return
    }
    if (queuedBytes + bytes > backend.batchBytes) {
      flush()
    }
    queue.push(request)
    queuedBytes += bytes
    if (queue.length >= backend.batchItems) {
      flush()
    } else {
      flushTimer ??= setTimeout(flush, backend.batchDelayMs)
    }
  }

  port1.onmessage = ({ data }) => {
    switch (data.type) {
      case 'TranslationsPort:GetEngineStatusRequest':
        port1.postMessage({
          type: 'TranslationsPort:GetEngineStatusResponse',
          status: 'ready',
        })
        break
      case 'TranslationsPort:Passthrough':
      case 'TranslationsPort:CachedTranslation':
        reply(data.translationId, data.cachedTranslation ?? null)
        break
      case 'TranslationsPort:TranslationRequest':
        enqueue(data)
        break
    }
  }
  return port2
}

let translationsDocument = null

function TranslateService(options) {
  apiKey = options?.key ?? ''
  let pageLanguage = ''
  return {
    isAvailable: () => true,
    getDetectedLanguage: () => pageLanguage || 'und',
    translatePage(sourceLang, targetLang, onProgress) {
      // Read before the Mozilla script overwrites documentElement.lang.
      pageLanguage ||= document.documentElement.lang
      translationsDocument?.destroy()
      // Like upstream element.js with IntersectionObserver: done once the
      // first content is back, while the rest translates as it scrolls in.
      let finished = false
      const finish = () => {
        if (!finished) {
          finished = true
          onProgress(100, true, 0)
        }
      }
      setTimeout(finish, kFinishFallbackMs)
      const newPort = () => createPort(sourceLang, targetLang, finish)
      translationsDocument = new TranslationsDocument(
        document,
        sourceLang,
        targetLang,
        /* innerWindowId= */ 1,
        newPort(),
        /* requestNewPort= */ () => translationsDocument.acquirePort(newPort()),
        /* reportVisibleChange= */ () => {},
        new LRUCache({
          sourceLanguage: sourceLang,
          targetLanguage: targetLang,
        }),
        /* isFindBarOpen= */ false,
      )
    },
    // Firefox restores by reloading the page.
    restore: () => location.reload(),
  }
}

// translate.js looks the service up here.
globalThis.google = { translate: { TranslateService } }
cr.googleTranslate.onTranslateElementLoad()

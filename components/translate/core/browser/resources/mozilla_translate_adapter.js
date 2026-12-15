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
// Translator.create() may wait for a language pack download indefinitely.
const kLocalBackendTimeoutMs = 2000

// Remote backend: securityOrigin + /translate_a/t.
const kRemotePath = '/translate_a/t'
// Text requests are escaped and sent as HTML too, so one request fits all.
const kRemoteParams = { client: 'te', v: '1.0', format: 'html' }
// merge() matches elements by this attribute and copies text only, so no
// other attribute (e.g. a URL) needs to leave the page.
const kTagRegExp = /<([a-z][^\s/>]*)[^>]*?(\/?)>/gi
const kTranslationsIdRegExp = / data-moz-translations-id="[^"]*"/
const kHtmlEscapes = { '&': '&amp;', '<': '&lt;', '>': '&gt;' }

// Local backend: an element tag (<N>, </N> or <N/>) or text.
const kLocalMarkupRegExp = /<(\/?)(\d+)(\/?)>|[^<]+|</g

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

// Elements the on-device backend keeps untranslated, as TranslationsDocument's
// contentExcludedNodeSelector. Set per page. The remote backend gets them as
// is: it drops translate="no" elements, and empty ones lose their place.
let excludedSelector = ''

function excludedSelectorFor(sourceLanguage) {
  return [
    `[lang]:not([lang|="${sourceLanguage}"])`,
    '[translate=no]',
    '.notranslate',
    '[contenteditable="true"]',
    '[contenteditable=""]',
    ...CONTENT_EXCLUDED_TAGS,
  ].join(',')
}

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
// Mozilla script's request throttle and the batching here. Firefox's values
// suit one local engine (localBackend); a server wants few large requests.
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

// On-device backend: Chromium's Translator API (//brave/components/translate/
// translate_kit). It translates text, so HTML goes text node by text node.
const localBackend = {
  // Firefox's throttle, one request at a time.
  activeRequestThreshold: 1,
  requestsPerPriority: 2,
  batchDelayMs: 0,
  batchItems: 1,
  batchBytes: Infinity,
  size: () => 0,
  // The Translator for the page's language pair.
  translator: null,

  translate(batch) {
    return Promise.all(batch.map((request) => this.translateOne(request)))
  },

  // Elements go as <N>...</N> or <N/>, numbered in document order:
  // brave_translate_kit translates the text in one piece and puts each tag
  // around the translation of what it wrapped.
  async translateOne({ sourceText, isHTML }) {
    // The model drops U+00A0 at the end of a sentence.
    const spaces = (text) => text.replaceAll('\u00a0', ' ')
    if (!isHTML) {
      return this.translator.translate(spaces(sourceText))
    }
    // DOMParser documents are inert. <body> keeps leading whitespace.
    const doc = new DOMParser().parseFromString(
      '<body>' + sourceText,
      'text/html',
    )
    const elements = []
    const encode = (node) =>
      [...node.childNodes]
        .map((child) => {
          if (child.nodeType === Node.TEXT_NODE) {
            return spaces(child.data)
          }
          if (child.nodeType !== Node.ELEMENT_NODE) {
            return ''
          }
          const n = elements.push(child) - 1
          // Content the Mozilla script does not translate (e.g. <style>)
          // stays as is.
          if (child.matches(excludedSelector)) {
            return `<${n}/>`
          }
          if (child.hasChildNodes()) {
            return `<${n}>${encode(child)}</${n}>`
          }
          // A line break ends the sentence: "Commons<br>Free media" is two.
          return child.tagName === 'BR' ? `\n<${n}/>` : `<${n}/>`
        })
        .join('')
    const translated = await this.translator.translate(encode(doc.body))
    // Shallow clones keep the data-moz-translations-id that merge() needs.
    const body = doc.createElement('body')
    const open = [{ node: body }]
    for (const [text, closing, n, empty] of translated.matchAll(
      kLocalMarkupRegExp,
    )) {
      const element = elements[n]
      if (!element) {
        open.at(-1).node.append(text)
      } else if (!closing) {
        const clone = element.cloneNode(element.matches(excludedSelector))
        open.at(-1).node.append(clone)
        if (!empty) {
          open.push({ node: clone, n })
        }
      } else if (open.length > 1 && open.at(-1).n === n) {
        open.pop()
      }
    }
    return body.innerHTML
  },
}

// The on-device backend if it translates the pair, else the remote one.
// create() fails if Translator is not exposed (the TranslationAPI feature),
// or the pair has no language pack.
async function pickBackend(sourceLanguage, targetLanguage) {
  try {
    localBackend.translator = await Promise.race([
      Translator.create({ sourceLanguage, targetLanguage }),
      new Promise((resolve, reject) =>
        setTimeout(() => reject(new Error('Timeout')), kLocalBackendTimeoutMs),
      ),
    ])
    return localBackend
  } catch (error) {
    // translate_script.cc sets kOnDeviceTranslationOnly.
    if (kOnDeviceTranslationOnly) {
      console.error('Brave translate: on-device translation failed:', error)
      throw error
    }
    // E.g. NotAllowedError: Chromium hides packs for languages outside the
    // browser languages, and then create() needs a user gesture.
    console.warn('Brave translate: no on-device translation:', error)
    return remoteBackend
  }
}

let backend = remoteBackend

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
      excludedSelector = excludedSelectorFor(sourceLang)
      const newPort = () => createPort(sourceLang, targetLang, finish)
      // The Mozilla script reads the throttle when it starts, so pick first.
      pickBackend(sourceLang, targetLang).then(
        (picked) => {
          backend = picked
          translationsDocument = new TranslationsDocument(
            document,
            sourceLang,
            targetLang,
            /* innerWindowId= */ 1,
            newPort(),
            /* requestNewPort= */ () =>
              translationsDocument.acquirePort(newPort()),
            /* reportVisibleChange= */ () => {},
            new LRUCache({
              sourceLanguage: sourceLang,
              targetLanguage: targetLang,
            }),
            /* isFindBarOpen= */ false,
          )
        },
        // No backend: translate.js reports a translation error.
        () => {
          if (!finished) {
            finished = true
            onProgress(0, true, true)
          }
        },
      )
    },
    // Firefox restores by reloading the page. Nothing to restore if the
    // translation never started.
    restore: () => translationsDocument && location.reload(),
  }
}

// translate.js looks the service up here.
globalThis.google = { translate: { TranslateService } }
cr.googleTranslate.onTranslateElementLoad()

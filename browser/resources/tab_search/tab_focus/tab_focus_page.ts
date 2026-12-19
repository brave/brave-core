// Copyright (c) 2025 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

import '//resources/cr_elements/cr_button/cr_button.js'
import '//resources/cr_elements/cr_input/cr_input.js'

import { loadTimeData } from '//resources/js/load_time_data.js'
import { CrLitElement } from '//resources/lit/v3_0/lit.rollup.js'

import type { BrowserProxy } from '../tab_search.mojom-webui.js'
import { browserProxyFactory } from '../tab_search.mojom-webui.js'

import { getHtml } from './tab_focus_page.html.js'
import { getCss } from './tab_focus_page.css.js'

export class TabFocusPageElement extends CrLitElement {
  static get is() {
    return 'tab-focus-page'
  }

  static override get styles() {
    return getCss()
  }

  override render() {
    return getHtml.bind(this)()
  }

  private apiProxy_: BrowserProxy = browserProxyFactory.getInstance()
  private listenerIds_: number[] = []

  private visibilityChangedListener_: () => void
  private elementVisibilityChangedListener_: IntersectionObserver
  private isElementVisible_ = false

  static override get properties() {
    return {
      availableHeight: { type: Number },
      topic: { type: String },
      topics_: { type: Array },
      undoTopic_: { type: String },
      isLoadingTopics: { type: Boolean },
      errorMessage: { type: String },
      noMatchingTabs_: { type: Boolean },
      needsPremium: { type: Boolean },
      showFRE_: { type: Boolean },
    }
  }

  protected accessor topics_: string[] = []
  protected accessor topic = ''
  protected accessor undoTopic_ = ''
  protected accessor noMatchingTabs_ = false
  protected accessor showFRE_ = loadTimeData.getBoolean(
    'showTabOrganizationFRE',
  )

  accessor availableHeight: number = 0
  accessor isLoadingTopics: boolean = false
  accessor errorMessage: string = ''
  accessor needsPremium: boolean = false

  constructor() {
    super()

    this.visibilityChangedListener_ = this.maybeUpdateSuggestedTopics_

    this.elementVisibilityChangedListener_ = new IntersectionObserver(
      (entries, _observer) => {
        this.onElementVisibilityChanged_(
          (entries[0]?.intersectionRatio ?? 0) > 0,
        )
      },
      { root: document.documentElement },
    )
  }

  protected onTopicInputChanged_(e: { value: string }) {
    this.topic = e.value
  }

  protected onFocusTabsClick_() {
    this.getFocusTabs_(this.topic)
  }

  protected onUndoClick_() {
    this.apiProxy_.handler.undoFocusTabs().then(() => {
      this.undoTopic_ = ''
    })
  }

  private setShowFRE_(show: boolean) {
    this.showFRE_ = show
  }

  private getFocusTabs_(topic: string) {
    this.undoTopic_ = ''
    this.noMatchingTabs_ = false
    this.apiProxy_.handler
      .getFocusTabs(topic)
      .then(({ windowCreated, error }) => {
        if (error) {
          this.errorMessage = error.message
          if (error.rateLimitedInfo) {
            this.needsPremium = !error.rateLimitedInfo.isPremium
          }
          return
        }
        this.errorMessage = ''
        if (windowCreated) {
          this.undoTopic_ = topic
        } else {
          // The request succeeded, no open tab was a close enough match.
          this.noMatchingTabs_ = true
        }
      })
  }

  protected getNoMatchingTabsMessage_() {
    return loadTimeData.getString('tabOrganizationNoMatchingTabsMessage')
  }

  private maybeUpdateSuggestedTopics_ = () => {
    // Don't update if it's already loading topics or when it's not visible.
    if (
      this.isLoadingTopics
      || document.visibilityState !== 'visible'
      || !this.isElementVisible_
    ) {
      return
    }

    this.isLoadingTopics = true
    this.apiProxy_.handler.getSuggestedTopics().then(({ topics, error }) => {
      this.isLoadingTopics = false
      if (error) {
        this.errorMessage = error.message
        if (error.rateLimitedInfo) {
          this.needsPremium = !error.rateLimitedInfo.isPremium
        }
        return
      }
      this.onSuggestTopicsUpdated(topics)
      this.errorMessage = ''
    })
  }

  private onSuggestTopicsUpdated(topics: string[]) {
    this.topics_ = topics
  }

  protected getTopicId_(index: number): string {
    return 'topicId' + index
  }

  protected getTopicWithoutEmoji_(topic: string): string {
    return topic.replace(/[^\x20-\x7F]/g, '').trimStart()
  }

  protected getTopicEmoji_(topic: string): string {
    return topic.match(/^\p{Emoji}/u)![0]
  }

  protected onTopicClick_(index: number) {
    if (this.topics_[index]) {
      this.getFocusTabs_(this.topics_[index])
    }
  }

  override connectedCallback() {
    super.connectedCallback()

    this.apiProxy_.handler
      .getTabFocusShowFRE()
      .then(({ showFRE }) => this.setShowFRE_(showFRE))

    const callbackRouter = this.apiProxy_.callbackRouter
    this.listenerIds_.push(
      callbackRouter.tabFocusShowFREChanged.addListener(
        this.setShowFRE_.bind(this),
      ),
    )

    document.addEventListener(
      'visibilitychange',
      this.visibilityChangedListener_,
    )
    this.elementVisibilityChangedListener_.observe(this)

    this.maybeUpdateSuggestedTopics_()
  }

  override disconnectedCallback() {
    super.disconnectedCallback()
    this.listenerIds_.forEach((id) =>
      this.apiProxy_.callbackRouter.removeListener(id),
    )

    document.removeEventListener(
      'visibilitychange',
      this.visibilityChangedListener_,
    )
    this.elementVisibilityChangedListener_.disconnect()
  }

  protected getTitle_(): string {
    return loadTimeData.getString('tabOrganizationTitle')
  }

  protected getSubtitle_(): string {
    return loadTimeData.getString('tabOrganizationSubtitle')
  }

  protected getSuggestedTopicsSubtitle_(): string {
    return loadTimeData.getString('tabOrganizationSuggestedTopicsSubtitle')
  }

  protected getSubmitButtonLabel_(): string {
    return loadTimeData.getString('tabOrganizationSubmitButtonLabel')
  }

  protected getUndoButtonLabel_(): string {
    return loadTimeData.getString('tabOrganizationUndoButtonLabel')
  }

  protected getWindowCreatedMessage_(): string {
    return loadTimeData.getStringF(
      'tabOrganizationWindowCreatedMessage',
      this.undoTopic_,
    )
  }

  protected getTopicInputPlaceholder_(): string {
    return loadTimeData.getString('tabOrganizationTopicInputPlaceholder')
  }

  protected getFooterMessage_(): string {
    return loadTimeData.getStringF('tabOrganizationSendTabDataMessage')
  }

  protected getLearnMoreLabel_(): string {
    return loadTimeData.getString('tabOrganizationLearnMoreLabel')
  }

  protected getGoPremiumButtonLabel_(): string {
    return loadTimeData.getString('tabOrganizationGoPremiumButtonLabel')
  }

  protected getDismissButtonLabel_(): string {
    return loadTimeData.getString('tabOrganizationDismissButtonLabel')
  }

  protected getPrivacyDisclaimerMessage_(): string {
    return loadTimeData.getString('tabOrganizationPrivacyDisclaimer')
  }

  protected getEnableButtonLabel_(): string {
    return loadTimeData.getString('tabOrganizationEnableButtonLabel')
  }

  protected onLearnMoreClick_() {
    this.apiProxy_.handler.openLearnMorePage()
  }

  protected onGoPremiumClick_() {
    this.apiProxy_.handler.openLeoGoPremiumPage()
  }

  protected onEnableTabFocusClick_() {
    this.apiProxy_.handler.setTabFocusEnabled()
  }

  protected onDismissErrorClick_() {
    this.errorMessage = ''
  }

  private onElementVisibilityChanged_(visible: boolean) {
    if (this.isElementVisible_ === visible) {
      return
    }

    this.isElementVisible_ = visible
    this.maybeUpdateSuggestedTopics_()
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'tab-focus-page': TabFocusPageElement
  }
}

customElements.define(TabFocusPageElement.is, TabFocusPageElement)

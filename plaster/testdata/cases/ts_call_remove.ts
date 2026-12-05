export class SearchPageElement extends PolymerElement {
  static get is() {
    return 'settings-search-page';
  }
}

customElements.define('settings-other-page', OtherPageElement);
customElements.define(SearchPageElement.is, SearchPageElement);

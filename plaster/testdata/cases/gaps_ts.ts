export class AppElement extends CrLitElement {
  static override get properties() {
    return {
      syncPrefs: {type: Object},
      chromeLabs: {type: Boolean},
    };
  }

  protected onChromeLabsClick_() {
    window.open('chrome://labs');
  }
}

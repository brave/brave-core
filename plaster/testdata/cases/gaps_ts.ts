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

export enum LegacyMode {
  OFF = 0,
  ON = 1,
}

export const CHROME_LABS_URL = 'chrome://labs';

export class AppElement extends CrLitElement {
  static override get properties() {
    return {
      syncPrefs: {type: Object},
    };
  }

  // protected onChromeLabsClick_() {
  //   window.open('chrome://labs');
  // }
}


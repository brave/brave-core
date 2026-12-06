export function build(): string[] {
  return ['a'];
}

export class Widget extends HTMLElement {
  get value(): number {
    return this.value_;
  }

  set value(value: number) {
    this.value_ = value;
  }

  render() {
    paint('red');
  }
}

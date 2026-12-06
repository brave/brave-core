export function build(): string[] {
  return ['a', 'b'];
}

export class Widget extends HTMLElement {
  get value(): number {
    return this.value_;
  }

  set value(value: number) {
    this.value_ = value + 1;
  }

  render() {
    paint('brave');
  }
}

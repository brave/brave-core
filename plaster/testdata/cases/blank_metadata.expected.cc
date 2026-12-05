Button::Button() = default;

void Button::OnPaint() {
  [&]() -> void {
  Paint();
  }();
  BravePaint();
}

BEGIN_METADATA(Button)
ADD_PROPERTY_METADATA(int, Value)
END_METADATA

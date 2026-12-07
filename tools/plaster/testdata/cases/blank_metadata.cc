Button::Button() = default;

void Button::OnPaint() {
  Paint();
}

BEGIN_METADATA(Button)
ADD_PROPERTY_METADATA(int, Value)
END_METADATA

int Widget::Count(int type) {
  return Lookup(type);
}

void Widget::Draw() {
  canvas->DrawImage(image_, 0, 0);
  switch (mode_) {
    case Mode::kLegacy:
      DrawLegacy();
      break;
    case Mode::kModern:
      break;
  }
}

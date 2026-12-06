int Widget::Count(int type) {
  return BraveCount(type, Count_ChromiumImpl(type));
}

int Widget::Count_ChromiumImpl(int type) {
  return Lookup(type);
}

void Widget::Draw() {
  BraveFilter([&] { canvas->DrawImage(image_, 0, 0); });
  switch (mode_) {
    case Mode::kModern:
      break;
  }
}

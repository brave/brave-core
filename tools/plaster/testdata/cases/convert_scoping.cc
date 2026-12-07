class Widget {
 public:
  int value_ = 1;
};

void Widget::Draw() {
  Paint(kRed);
}

void Update(int a) {
  Refresh(a);
}

void Update(double a) {
  Refresh(a);
}

void Close() {
  Finish();
}

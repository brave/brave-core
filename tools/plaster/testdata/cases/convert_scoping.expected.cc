class Widget {
 public:
  int value_ = 2;
};

void Widget::Draw() {
  Paint(kBrave);
}

void Update(int a) {
  RefreshBrave(a);
}

void Update(double a) {
  Refresh(a);
}

void Close() {
  FinishBrave();
}

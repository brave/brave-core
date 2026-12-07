class Button : public views::View {
  METADATA_HEADER(Button, views::View)

 public:
  Button();

 protected:
  void BraveOnPaint();
  virtual void OnPaint();
};

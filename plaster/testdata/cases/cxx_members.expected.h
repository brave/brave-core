class Widget : public BraveView, public Observer {
 public:
  Widget();
  ~Widget() override;
  virtual int GetCount();

 private:
  FRIEND_TEST_ALL_PREFIXES(BraveWidgetTest, Count);
  FRIEND_TEST_ALL_PREFIXES(BraveWidgetTest, Reset);
  int count_;
};

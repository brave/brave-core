class Widget : public views::View, public Observer {
 public:
  Widget();
  ~Widget() override;
  int GetCount() const;

 private:
  const int count_;
};

class Foo {
 public:
  void Bar();

 protected:
  virtual void First() = 0;
  virtual void Last() = 0;

 private:
  int baz_;
};

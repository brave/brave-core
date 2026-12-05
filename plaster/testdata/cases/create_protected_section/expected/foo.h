class Foo {
 public:
  void Bar();

 protected:
  virtual void Hook() = 0;

 private:
  int qux_;
};

class Foo_ChromiumImpl {
 public:
  Foo_ChromiumImpl();
  virtual ~Foo_ChromiumImpl();
  virtual void Bar();

 protected:
  virtual void Hook() = 0;
  int baz_;

 private:
  friend class Foo;
  int qux_;
};

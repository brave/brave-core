class Foo {
 public:
  void Bar();

 private:
  int baz_;
};

class Last {
 public:
  void Bar();
};

class Outer {
 public:
  class Inner {
   public:
    void Bar();

   private:
    int baz_;
  };
};

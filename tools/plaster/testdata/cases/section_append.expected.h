class Foo {
 public:
  void Bar();

  void Brave();
  void AlsoBrave();

 private:
  int baz_;
};

class Last {
 public:
  void Bar();
  void Brave();
};

class Outer {
 public:
  class Inner {
   public:
    void Bar();

    void Brave();

   private:
    friend class Brave;
    int baz_;
  };
};

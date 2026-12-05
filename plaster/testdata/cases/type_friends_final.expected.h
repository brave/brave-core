class Foo : public Bar {
 public:
  void Run();

 private:
  friend class BraveFoo;
  friend class BraveFooTest;
  int count_;
};

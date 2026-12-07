class Foo {
 private:
  friend class BraveFooBrowserTest;
  friend class BraveFoo;
  friend class BraveFooTest;
  int count_;
};

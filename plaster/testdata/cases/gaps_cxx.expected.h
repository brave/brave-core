class Foo {
 public:
#if !BUILDFLAG(IS_ANDROID)
  Foo();
#endif  // !BUILDFLAG(IS_ANDROID)
  void Reload_ChromiumImpl();
#if 0
  bool CanReload() const;
#endif
};

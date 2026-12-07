class Launcher_ChromiumImpl {
 public:
  Launcher_ChromiumImpl();
  virtual void OnFinished();

 protected:
  virtual void Second(
      int value) = 0;
  virtual void First() = 0;

 private:
  friend class Launcher;
  int count_;
};

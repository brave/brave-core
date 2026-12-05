class CONTENT_EXPORT Delegate
#if BUILDFLAG(IS_MAC)
    : public MacObserver
#endif
{
 public:
  virtual void Run();
};

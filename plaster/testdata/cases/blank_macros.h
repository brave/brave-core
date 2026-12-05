#include "base/component_export.h"

class COMPONENT_EXPORT(CONTENT) Widget
    : public Base
#if BUILDFLAG(IS_MAC)
    , public MacObserver
#endif
{
 public:
  Widget();

 private:
  int value_;
};

class CONTENT_EXPORT Delegate {
 public:
  virtual ~Delegate();
  void Run();
};

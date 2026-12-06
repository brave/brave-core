#include "chrome/browser/foo.h"

Foo::Foo() = default;

Foo::~Foo() = default;

const char* Name(Mode mode) {
#if 0
  switch (mode) {
    case Mode::kA:
      return "a";
  }
#endif
  return "";
}

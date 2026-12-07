#include "chrome/browser/foo.h"

BASE_FEATURE(kChromeLabs, base::FEATURE_ENABLED_BY_DEFAULT);

namespace internal {
int Helper() { return 1; }
}  // namespace internal

Foo::Foo() = default;

Foo::~Foo() = default;

static_assert(sizeof(Foo) == 16, "Foo grew");

const char* Name(Mode mode) {
  switch (mode) {
    case Mode::kA:
      return "a";
  }
  return "";
}

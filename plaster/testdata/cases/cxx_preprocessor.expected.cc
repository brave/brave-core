#include "build/build_config.h"

#define TOOLBAR_ACTION_IDS \
  E(kActionShowBrave) \
  E(kActionShowA)          \
  E(kActionShowB) \
  E(kActionShowShields)

#if BUILDFLAG(IS_ANDROID) && BUILDFLAG(ENABLE_EXTENSIONS_CORE)
void A();
#endif

#if BUILDFLAG(IS_ANDROID) && BUILDFLAG(ENABLE_EXTENSIONS_CORE)  // Comment.
void B();
#elif BUILDFLAG(IS_WIN) || \
    BUILDFLAG(IS_MAC) || BUILDFLAG(IS_LINUX)
void C();
#endif

#if BUILDFLAG(IS_ANDROID)
BASE_OVERRIDDEN_FEATURE(kFoo, "Foo", base::FEATURE_DISABLED_BY_DEFAULT);
#else
BASE_FEATURE(kFoo, "Foo", base::FEATURE_DISABLED_BY_DEFAULT);
#endif

static_assert(70 + 1 == syncer::GetNumDataTypes(), "Update the list.");

BEGIN_METADATA(Button)
ADD_PROPERTY_METADATA(int, Value)
ADD_PROPERTY_METADATA(bool, BraveMode)
END_METADATA

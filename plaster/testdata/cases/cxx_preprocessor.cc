#include "build/build_config.h"

#define TOOLBAR_ACTION_IDS \
  E(kActionShowA)          \
  E(kActionShowB)

#if BUILDFLAG(ENABLE_DESKTOP_ANDROID_EXTENSIONS)
void A();
#endif

#if BUILDFLAG(ENABLE_DESKTOP_ANDROID_EXTENSIONS)  // Comment.
void B();
#elif BUILDFLAG(IS_WIN) || \
    BUILDFLAG(IS_MAC)
void C();
#endif

#if BUILDFLAG(IS_ANDROID)
BASE_FEATURE(kFoo, "Foo", base::FEATURE_ENABLED_BY_DEFAULT);
#else
BASE_FEATURE(kFoo, "Foo", base::FEATURE_DISABLED_BY_DEFAULT);
#endif

static_assert(70 == syncer::GetNumDataTypes(), "Update the list.");

BEGIN_METADATA(Button)
ADD_PROPERTY_METADATA(int, Value)
END_METADATA

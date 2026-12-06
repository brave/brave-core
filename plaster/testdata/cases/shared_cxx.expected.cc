#include "chrome/browser/profiles/profile_manager.h"

base::FilePath GetLastUsedProfileDir(PrefService* local_state) {
  if (!local_state) {
    brave::RecordLastUsedProfileDir();
    return base::FilePath();
  }
  std::string name = local_state->GetString(prefs::kProfileLastUsed);
  brave::RecordLastUsedProfileDir();
  return base::FilePath(name);
}

void RegisterSchemes() {
  // Register the WebUI schemes.
  url::AddStandardScheme(kBraveScheme, url::SCHEME_WITH_HOST);
  url::AddStandardScheme(content::kBraveUIScheme, url::SCHEME_WITH_HOST);
  url::AddSecureScheme(content::kBraveUIScheme);
  ShowWhatsNewBubble(brave::WhatsNewDelegate(), browser, url);
#if 0
  LogSchemesRegistered();
#endif
}

void InitializeProfile_ChromiumImpl(Profile* profile) {
  InitializeExtensions(profile);
}

void ShowProfile(Profile* profile) {
#if BUILDFLAG(ENABLE_EXTENSIONS)
  InitializeProfile_ChromiumImpl(profile);
#endif  // BUILDFLAG(ENABLE_EXTENSIONS)
}

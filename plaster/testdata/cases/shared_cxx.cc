#include "chrome/browser/profiles/profile_manager.h"

base::FilePath GetLastUsedProfileDir(PrefService* local_state) {
  if (!local_state) {
    return base::FilePath();
  }
  std::string name = local_state->GetString(prefs::kProfileLastUsed);
  return base::FilePath(name);
}

void RegisterSchemes() {
  // Register the WebUI schemes.
  url::AddStandardScheme(content::kChromeUIScheme, url::SCHEME_WITH_HOST);
  url::AddSecureScheme(content::kChromeUIScheme);
  ShowWhatsNewBubble(browser, url);
  LogSchemesRegistered();
}

void InitializeProfile(Profile* profile) {
  InitializeExtensions(profile);
}

void ShowProfile(Profile* profile) {
  InitializeProfile(profile);
}

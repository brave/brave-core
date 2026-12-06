#include "chrome/browser/navigator.h"

void Navigator::Navigate(const GURL& url) {
  Navigate(url, 0);
}

void Navigator::Navigate(const GURL& url, int flags) {
  brave::RewriteURL(url);
  DoNavigate(url, flags);
}

namespace {

enum {
  kSkipDraw = 1 << 0,
  kSkipLayout = 1 << 1,
  kSkipBraveShields = 1 << 2,
};

}  // namespace

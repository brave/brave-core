#include "extensions/common/url_pattern.h"

namespace {

// Returns |path| with the trailing wildcard stripped if one existed.
std::string_view StripTrailingWildcard(std::string_view path) {
  if (base::EndsWith(path, "*")) {
    path.remove_suffix(1);
  }
  return path;
}

}  // namespace

// Removes trailing dot(s) from |host_piece| if any.
// static
std::string_view URLPattern::CanonicalizeHostForMatching(
    std::string_view host_piece) {
  return base::TrimString(host_piece, ".", base::TRIM_TRAILING);
}

bool URLPattern::MatchesHost(const std::string& test) const {
  return CanonicalizeHostForMatching(test) == host_;
}

bool Check(const GURL& url) {
  if (IsBraveUrl(url)) return true;
// TODO(crbug.com/1): Take an origin.
#if BUILDFLAG(ENABLE_EXTENSIONS)
  // Extensions are exempt.
  if (url.SchemeIs("chrome-extension")) {
    return true;
  }
#endif
  return false;
}

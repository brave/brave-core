# Brave builds these sources on Android only.
gn.target("android_only", wrap = gn_if("is_android"))

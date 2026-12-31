# Rules for the flavors distributed outside of Google Play: logs and stack traces stay readable
# without the mapping.txt of the exact build. F-Droid builds the APK itself, so we never have its mapping.
-dontobfuscate
# Optimization renumbers source lines in stack traces and logs, see
# https://github.com/organicmaps/organicmaps/issues/6559#issuecomment-1812039926
-dontoptimize

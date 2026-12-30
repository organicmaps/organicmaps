#pragma once

#include <string>

/// Extracts the APK's ICU data if needed and returns the directory to pass to ICU.
/// A failed update can reuse a cached archive for the same ICU major.
std::string PrepareICUDataFromApk(std::string const & apkPath, std::string const & writableDir);

void InitTransliterationInstanceWithDefaultDirs();

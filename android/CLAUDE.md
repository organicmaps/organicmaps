# Android-Specific Agent Instructions

## Project structure
- `app/` -- main application (Activities, Fragments, UI)
- `sdk/` -- core SDK wrapping C++ framework via JNI
- `libs/car/` -- Android Auto / Automotive screens
- `libs/` -- feature libraries (api, branding, downloader, routing, utils)
- `sdk/car/` -- SDK Car module; `sdk/widgets/` -- lane and speed limit widgets

## Build variants
- Flavors: `google` (Play Store), `fdroid`, `web`, `huawei`
- Types: `debug`, `release`, `beta`
- Architecture flags: `-Parm64` (default), `-Parm32`, `-Px86`, `-Px86_64`
- Build: `cd android && ./gradlew assembleGoogleDebug -Parm64`
- Dependency versions: `gradle/libs.versions.toml`

## JNI bridge pattern
Java native methods in `Framework.java` / `OrganicMaps.java` map to C++ in `sdk/src/main/cpp/`:
```java
// Java side (sdk/src/main/java/app/organicmaps/sdk/Framework.java):
public static native int nativeGetDrawScale();
```
```cpp
// C++ side (sdk/src/main/cpp/...):
JNIEXPORT jint Java_app_organicmaps_sdk_Framework_nativeGetDrawScale(JNIEnv * env, jclass)
{
  return static_cast<jint>(GetFramework().GetDrawScale());
}
// String conversion: jni::ToNativeString(env, jstring), jni::ToJavaString(env, char const *)
// JNI helpers: sdk/src/main/cpp/app/organicmaps/sdk/core/jni_helper.hpp
```

## Activity lifecycle
- Extend `BaseMwmFragmentActivity` and put screen setup in `onSafeCreate()`.
  Feature screens opened before maps load redirect through `SplashActivity` and start fresh.
  Setup-only screens can return `false` from `requiresMapsReady()` to open after C++ core initialization.
- Use `BaseMwmFragment` with `OnBackPressListener` interface
- Thread safety: use `Handler(Looper.getMainLooper())` for UI updates from native callbacks

## Key classes
- `MwmApplication` -- Application singleton, lifecycle management
- `SplashActivity` -- startup/initialization entry point
- `MwmActivity` -- main map activity (hosts fragments for search, routing, editor, etc.)
- `Framework.java` -- native methods bridging to the C++ `Framework`
- `OrganicMaps.java` -- SDK initialization and platform setup
- `Map.java` -- surface rendering, touch events, widget management

## Android Auto / Automotive
- Screen-based navigation (not Activity-based): `MapScreen`, `SearchScreen`, `PlaceScreen`
- Uses AndroidX Car App library (`androidx.car.app`)
- `CarAppServiceBase` / `CarAppSessionBase` -- service and session lifecycle
- Separate manifest for car permissions (`NAVIGATION_TEMPLATES`, `ACCESS_SURFACE`)

## Testing
- JUnit 4 with Mockito
- Run unit tests in `app/src/test/java/` and `sdk/src/test/java/` with
  `cd android && ./gradlew app:testGoogleDebug sdk:testDebug`
- Run instrumentation tests in `sdk/src/androidTest/java/` on an emulator or device with
  `cd android && ./gradlew sdk:connectedDebugAndroidTest`
- Run the lint checks required by CI with `cd android && ./gradlew lintAllModules`
- If applicable, test and review landscape/portrait, dark/light mode, LTR/RTL, phone/tablet layouts, and activity state restoration ("Don't keep activities")

## Java to Kotlin porting
- Readability over brevity — don't chain multiple scope functions or use clever one-liners that obscure intent
- Use Kotlin features when they genuinely improve the code, not for the sake of being "more Kotlin"
- Remember that Kotlin code is called from Java modules — use `@JvmStatic`, `@JvmOverloads`, `@JvmField` where needed for clean interop
- Prefer idiomatic Kotlin over a 1:1 Java translation:
  - `data class` instead of POJOs with manual `equals`/`hashCode`/`toString`
  - Scope functions (`let`, `apply`, `also`, `with`, `run`) for single, non-nested usage — avoid chaining or nesting them
  - Kotlin null-safety (`?.`, `?:`) instead of `@Nullable`/`@NonNull` annotations and manual null checks; avoid `!!` except where the value is provably non-null
  - Where the [error handling policy](../CLAUDE.md#error-handling-policy) calls for checks, prefer `require()` for arguments and `check()` for state
  - `val` by default; `var` only when mutation is necessary
  - `listOf`/`mapOf`/`setOf` (immutable) by default; mutable variants only when needed
  - Extension functions instead of static utility methods where it improves readability
  - `sealed class`/`sealed interface` instead of abstract classes with restricted hierarchies
  - `when` expressions instead of `if-else` chains and `switch` statements
- Preserve public API and behavior unless the ticket explicitly says otherwise
- When converting a Java utility class to Kotlin top-level functions, use `@file:JvmName("ClassName")` to preserve static call sites for Java callers
- Keep the diff reviewable — large files can be ported incrementally

## Important notes
- Minimum SDK: 21; target SDK: latest stable
- Java 17 source/target; Kotlin enabled in `app` module, other modules can opt in via `enableKotlin = true` in `build.gradle`
- Run `ktlint --editorconfig=android/.editorconfig --format <file.kt>` after creating or editing Kotlin files
- Run `cd android && ./gradlew :app:detektCheck` to verify Kotlin naming and code quality; config in `android/detekt.yml`
- NDK version: 29+; CMake: 3.22.1+
- Deep link schemes: `geo://`, `om://`, `ge0://`, `ge0.me` (HTTP/HTTPS)
- Permissions validated at build time via `permission-checker.gradle`
- R8: Google Play builds are optimized and obfuscate only third-party code; their stack traces and log lines need `mapping.txt` (see [docs/RELEASE_MANAGEMENT.md](../docs/RELEASE_MANAGEMENT.md)). Web, F-Droid and Huawei builds use `-dontobfuscate -dontoptimize` (`app/proguard-rules-readable.pro`)
- When editing translations in `app/src/main/res/values*/strings.xml` or store metadata, follow the
  [translation guidelines](../data/CLAUDE.md#when-translating-content-from-english)
- Referencing a new `R.string.some_id` before its string resources are regenerated is allowed when a following `[strings] Regenerated` commit in the same PR supplies them. Do not flag this commit ordering as a missing-resource or compilation issue during review.

# Add project specific ProGuard rules here.
# You can control the set of applied configuration files using the
# proguardFiles setting in build.gradle.
#
# For more details, see
#   http://developer.android.com/guide/developing/tools/proguard.html

# If your project uses WebView with JS, uncomment the following
# and specify the fully qualified class name to the JavaScript interface
# class:
#-keepclassmembers class fqcn.of.javascript.interface.for.webview {
#   public *;
#}

# Uncomment this to preserve the line number information for
# debugging stack traces.
-keepattributes SourceFile,LineNumberTable

# If you keep the line number information, uncomment this to
# hide the original source file name.
#-renamesourcefileattribute SourceFile

# For Guava used by Android Auto
-dontwarn java.lang.reflect.AnnotatedType

# Optimize the Google build for Play's DEX size and coverage targets (see issue #14000).
# Obfuscate only third-party code: Organic Maps class names and most method names stay readable in logs and stack
# traces. Lambda bodies and private methods that R8 makes static still get short names.
# Flavors distributed outside of Google Play disable both in proguard-rules-readable.pro.
-keepnames,allowoptimization class app.organicmaps.** { *; }

# Play 26122301 hit SIGSEGV in OkHttp 5.5.1's JIT-compiled toCanonicalHost during map downloads.
# The cause is unconfirmed. Keep the IDNA lookup separate and recheck the class name on OkHttp updates.
# Remove this rule if the same crash recurs with it or the underlying cause is fixed.
# https://github.com/organicmaps/organicmaps/issues/14702
-keep,allowshrinking,allowobfuscation class okhttp3.internal.idn.IdnaMappingTable { *; }

# Room: keep no-arg constructors for generated _Impl classes (room-runtime:2.6.1 rule is insufficient for R8 full mode)
# WorkManager also opens its generated database in builds without Firebase.
-keep class * extends androidx.room.RoomDatabase { <init>(); }

# Firebase: keep no-arg constructors for component registrars (fixed in firebase-components:19.0.0, needed for 18.0.0)
-keep class * implements com.google.firebase.components.ComponentRegistrar { <init>(); }

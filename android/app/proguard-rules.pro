# Keep source names and line numbers so retrace can restore stack traces.
-keepattributes SourceFile,LineNumberTable

# For Guava used by Android Auto
-dontwarn java.lang.reflect.AnnotatedType

# Optimize the Google build for Play's DEX size and coverage targets (see issue #14000).
# Obfuscate only third-party code: Organic Maps class names and most method names stay readable in logs and stack
# traces. Lambda bodies and private methods that R8 makes static still get short names.
# Flavors distributed outside of Google Play disable both in proguard-rules-readable.pro.
-keepnames,allowoptimization class app.organicmaps.** { *; }

# Room: keep no-arg constructors for generated _Impl classes (room-runtime:2.6.1 rule is insufficient for R8 full mode)
# WorkManager also opens its generated database in builds without Firebase.
-keep class * extends androidx.room.RoomDatabase { <init>(); }

# Firebase: keep no-arg constructors for component registrars (fixed in firebase-components:19.0.0, needed for 18.0.0)
-keep class * implements com.google.firebase.components.ComponentRegistrar { <init>(); }

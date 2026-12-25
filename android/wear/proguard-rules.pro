-keepattributes SourceFile,LineNumberTable

# Obfuscate only third-party code: Organic Maps class names stay readable in logcat tags and stack traces.
-keepnames,allowoptimization class app.organicmaps.** { *; }

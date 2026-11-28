// AGP 8.5.0 and Gradle 8.9 are the destination's pinned toolchain; Kotlin 2.1.0 is the release whose
// Gradle plugin covers both (it supports AGP 7.3.1 and newer, and Gradle up to 8.11).  From Kotlin
// 2.0 the Compose compiler is a Gradle plugin of its own - org.jetbrains.kotlin.plugin.compose - and
// it must carry exactly the Kotlin version; composeOptions.kotlinCompilerExtensionVersion is gone.
plugins {
    id("com.android.application") version "8.5.0" apply false
    id("org.jetbrains.kotlin.android") version "2.1.0" apply false
    id("org.jetbrains.kotlin.plugin.compose") version "2.1.0" apply false
}

tasks.register("clean", Delete::class) {
    delete(buildDir)
}

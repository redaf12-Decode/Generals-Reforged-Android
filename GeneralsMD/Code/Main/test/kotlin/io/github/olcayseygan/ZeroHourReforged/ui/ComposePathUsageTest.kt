// Copyright 2026 İlyas Akın
// GPL-3.0-or-later
package io.github.olcayseygan.ZeroHourReforged.ui

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

/**
 * Guards the APK's native payload: Compose's Path API and the JNI library behind it.
 *
 * <p>`androidx.graphics:graphics-path` (a dependency of Compose's `ui-graphics`) ships
 * `libandroidx.graphics.path.so`, the native half of the `PathIterator` backport. It is dropped from
 * the APK by `app/build.gradle.kts` because it is unreachable here: from API 34 Compose iterates a
 * path with the platform's `android.graphics.PathIterator`, and this app's `minSdk` is 34, so the
 * backport is never loaded. That reasoning has two premises, and both are asserted here rather than
 * assumed:
 *
 * <ul>
 *   <li>no screen uses a Compose path at all - so nothing can ask for iteration in the first place;
 *   <li>`minSdk` is still 34 - so Compose keeps choosing the platform implementation.
 * </ul>
 *
 * <p>When either fails this test fails, which is the signal to delete the `excludes` line in
 * `app/build.gradle.kts` (and keep the library in the APK) instead of shipping a launcher that dies
 * with `UnsatisfiedLinkError` on the first `Path.iterator()`.
 */
class ComposePathUsageTest {

    private val module: File = File(System.getProperty("zerohour.module.dir") ?: ".")

    /**
     * The Compose path surface. A screen that starts using any of these makes the native library
     * reachable again, so the exclusion must be revisited; `drawPath`/`clipPath` are deliberately not
     * listed, because drawing a path does not iterate it and needs no native code.
     */
    private val pathApis = listOf(
        "androidx.compose.ui.graphics.Path",
        "androidx.compose.ui.graphics.PathMeasure",
        "androidx.compose.ui.graphics.vector.PathParser",
        "androidx.graphics.path",
    )

    @Test
    fun noScreenUsesAComposePath() {
        val sources = listOf(module.resolve("src/main/kotlin"), module.resolve("src/main/java"))
            .filter { it.isDirectory }
            .flatMap { root -> root.walkTopDown().filter { it.isFile && it.extension in setOf("kt", "java") } }
            .toList()
        assertTrue("no sources found under ${module.absolutePath}", sources.isNotEmpty())

        val offenders = sources.flatMap { file ->
            val text = file.readText()
            pathApis.filter { text.contains(it) }.map { "${file.relativeTo(module)}: $it" }
        }
        assertFalse(
            "a screen uses Compose's Path API, so libandroidx.graphics.path.so is no longer " +
                "unreachable: remove the jniLibs exclude in app/build.gradle.kts. Found: $offenders",
            offenders.isNotEmpty(),
        )
    }

    @Test
    fun theBackportLibraryStaysExcludedWhileItIsUnused() {
        val buildFile = module.resolve("build.gradle.kts")
        assertTrue("no ${buildFile.absolutePath}", buildFile.isFile)
        val build = buildFile.readText()
        assertTrue(
            "app/build.gradle.kts no longer excludes libandroidx.graphics.path.so; either the " +
                "exclusion was removed on purpose (then delete this test) or it was lost",
            build.contains("libandroidx.graphics.path.so") && build.contains("excludes.add"),
        )
        // The exclusion is only sound while Compose picks the platform PathIterator, which is API 34.
        val minSdk = Regex("minSdk\\s*=\\s*(\\d+)").find(build)?.groupValues?.get(1)?.toInt()
        assertTrue("minSdk not found in app/build.gradle.kts", minSdk != null)
        assertTrue(
            "minSdk is $minSdk: below API 34 Compose iterates paths with the backport and needs " +
                "libandroidx.graphics.path.so in the APK",
            minSdk!! >= 34,
        )
    }
}

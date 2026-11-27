// Copyright 2026 İlyas Akın
// GPL-3.0-or-later
package io.github.olcayseygan.ZeroHourReforged.ui

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

/**
 * Guards what `painterResource` is allowed to load.
 *
 * <p>A resource id is resolved at runtime, so the compiler cannot tell a decodable image from one
 * Compose refuses. The launcher was killed by exactly that: `R.mipmap.ic_launcher` resolves to the
 * adaptive icon (`mipmap-anydpi-v26/ic_launcher.xml`), which is neither a `<vector>` nor a bitmap, so
 * `painterResource` threw `IllegalArgumentException: Only VectorDrawables and rasterized asset types
 * are supported` during the first composition and the application closed.
 *
 * <p>[`LauncherStartupTest`] executes the same path and is the real gate; this rule states it directly
 * and fails in a second, on the file that caused it, even if the runtime test is ever removed.
 */
class ComposeResourceLoadTest {

    private val module: File = File(System.getProperty("zerohour.module.dir") ?: ".")

    /** `painterResource` and `imageResource` both decode through the same restricted loader. */
    private val imageApi = Regex("""\b(painterResource|imageResource)\s*\(\s*R\.(\w+)\.(\w+)""")

    /**
     * The file's code without its comments. The rule is about calls, and a comment that quotes the
     * call it explains is not one - the fixed call site documents the old one verbatim.
     */
    private fun codeOf(file: File): String = file.readText()
        .replace(Regex("""(?s)/\*.*?\*/"""), "")
        .replace(Regex("""(?m)//.*$"""), "")

    private val sources: List<File> by lazy {
        listOf(module.resolve("src/main/kotlin"), module.resolve("src/main/java"))
            .filter { it.isDirectory }
            .flatMap { root -> root.walkTopDown().filter { it.isFile && it.extension in setOf("kt", "java") } }
            .toList()
    }

    @Test
    fun nothingLoadsAnAdaptiveIconWithPainterResource() {
        assertTrue("no sources found under ${module.absolutePath}", sources.isNotEmpty())

        val offenders = sources.flatMap { file ->
            imageApi.findAll(codeOf(file))
                .filter { it.groupValues[2] == "mipmap" }
                .map { "${file.relativeTo(module)}: ${it.value}" }
                .toList()
        }
        assertFalse(
            "an adaptive icon cannot be loaded with painterResource: draw the icon's background " +
                "colour and its foreground vector instead, which is what the system does. Found: " +
                offenders,
            offenders.isNotEmpty(),
        )
    }

    @Test
    fun everyLoadedDrawableIsAVectorOrABitmap() {
        val drawables = sources.flatMap { file ->
            imageApi.findAll(codeOf(file))
                .filter { it.groupValues[2] == "drawable" }
                .map { it.groupValues[3] to file.relativeTo(module) }
                .toList()
        }
        val res = module.resolve("src/main/res")
        // The qualifier is not part of the resource name: a bitmap in drawable-nodpi is just as
        // decodable as one in drawable, and a vector can carry a density qualifier too.
        val drawableDirs = res.listFiles()
            ?.filter { it.isDirectory && it.name.startsWith("drawable") }
            .orEmpty()
        for ((name, file) in drawables) {
            val bitmap = drawableDirs.any { dir ->
                listOf("png", "jpg", "jpeg", "webp").any { dir.resolve("$name.$it").isFile }
            }
            if (bitmap) continue
            val xml = drawableDirs.firstNotNullOfOrNull { dir ->
                dir.resolve("$name.xml").takeIf { it.isFile }
            }
            assertTrue(
                "$file loads drawable/$name, which is neither a bitmap nor a vector: Compose " +
                    "cannot decode it",
                xml != null && xml.readText().contains("<vector"),
            )
        }
    }
}

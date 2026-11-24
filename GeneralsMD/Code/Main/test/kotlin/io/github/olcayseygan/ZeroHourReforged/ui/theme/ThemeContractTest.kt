// Copyright 2026 Ilyas Akin
// GPL-3.0-or-later
package io.github.olcayseygan.ZeroHourReforged.ui.theme

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.w3c.dom.Document
import org.w3c.dom.Element
import java.io.File
import javax.xml.parsers.DocumentBuilderFactory

/**
 * The theme and manifest contract the launcher depends on, asserted against the staged files.
 *
 * <p>A theme is a string reference resolved at runtime, so none of this fails to compile when it is
 * wrong: an Activity can name a theme that does not exist, the game surface can inherit a
 * presentation theme, a night configuration can lose the base style and silently fall back to
 * light, or a theme item can point at a colour that only exists in one configuration. Each of those
 * is a green build and a broken screen, so this test is what fails instead.
 *
 * <p>It reads the module Gradle is building (`zerohour.module.dir`, staged by
 * `Tools/android-packages.sh`), so it checks the files that go into the APK, not a copy.
 */
class ThemeContractTest {

    private val module: File = File(System.getProperty("zerohour.module.dir") ?: ".")

    private val gameTheme = "Theme.ZeroHourReforged"
    private val baseTheme = "Theme.ZeroHourReforged.Presentation.Base"
    private val setupTheme = "Theme.ZeroHourReforged.Setup"
    private val compatibilityTheme = "Theme.ZeroHourReforged.Compatibility"

    /** The colours the night configuration swaps; the rest are configuration-independent. */
    private val nightSwappedColours =
        setOf("window_background", "window_surface", "window_splash_background")

    private data class Style(val parent: String?, val items: Map<String, String>)

    private val lightThemes by lazy { stylesOf(res("values", "themes.xml")) }
    private val nightThemes by lazy { stylesOf(res("values-night", "themes.xml")) }
    private val lightColours by lazy { colourNames(res("values", "colors.xml")) }
    private val nightColours by lazy { colourNames(res("values-night", "colors.xml")) }
    private val stringNames by lazy { namesOf(res("values", "strings.xml"), "string") }
    private val manifest by lazy { parse(module.resolve("src/main/AndroidManifest.xml")) }

    // --- the resources exist ---------------------------------------------------------------

    @Test
    fun everyThemeResourceIsPresent() {
        assertTrue(lightThemes.containsKey(gameTheme))
        assertTrue(lightThemes.containsKey(baseTheme))
        assertTrue(lightThemes.containsKey(setupTheme))
        assertTrue(lightThemes.containsKey(compatibilityTheme))
        assertTrue(
            "the night configuration must override $baseTheme",
            nightThemes.containsKey(baseTheme),
        )
        assertTrue(lightColours.isNotEmpty())
        assertTrue(nightColours.isNotEmpty())
        assertTrue(stringNames.isNotEmpty())
    }

    // --- inheritance -----------------------------------------------------------------------

    @Test
    fun theGameThemeIsFullscreenAndNeverAPresentationTheme() {
        val game = requireStyle(lightThemes, gameTheme)
        assertEquals("android:Theme.NoTitleBar.Fullscreen", game.parent)
        assertEquals("true", game.items["android:windowFullscreen"])
        // The game surface must not pick up the launcher's window colours or bar settings.
        assertEquals("@android:color/black", game.items["android:windowBackground"])
        assertFalse(
            "the game theme must not reference a presentation colour: ${game.items}",
            game.items.values.any { it.startsWith("@color/") },
        )
        assertFalse(game.items.containsKey("android:windowLightStatusBar"))
    }

    @Test
    fun thePresentationScreensInheritTheBaseTheme() {
        // The children carry no items of their own: they inherit the base, which is what lets the
        // night configuration move both screens to the dark window by redefining one style.
        assertEquals(baseTheme, requireStyle(lightThemes, setupTheme).parent)
        assertEquals(baseTheme, requireStyle(lightThemes, compatibilityTheme).parent)
        assertEquals(emptyMap<String, String>(), requireStyle(lightThemes, setupTheme).items)

        val base = requireStyle(lightThemes, baseTheme)
        assertTrue(
            "the base must be a Material theme: ${base.parent}",
            base.parent!!.startsWith("android:Theme.Material"),
        )
        assertFalse(
            "a presentation theme must not be fullscreen: ${base.items}",
            base.items.containsKey("android:windowFullscreen"),
        )
        assertEquals("true", base.items["android:windowNoTitle"])
        assertEquals("false", base.items["android:windowActionBar"])
        assertEquals("true", base.items["android:windowLightStatusBar"])
    }

    @Test
    fun theNightConfigurationOnlyOverridesTheBase() {
        assertTrue(
            "night-only styles are never reached by a name the manifest does not use: " +
                "${nightThemes.keys - lightThemes.keys}",
            nightThemes.keys.all { lightThemes.containsKey(it) },
        )
        assertFalse(
            "the screens must inherit the night base, not redeclare themselves in it",
            nightThemes.containsKey(setupTheme) || nightThemes.containsKey(compatibilityTheme),
        )

        val night = requireStyle(nightThemes, baseTheme)
        val light = requireStyle(lightThemes, baseTheme)
        assertTrue(
            "the night base must be a dark Material theme: ${night.parent}",
            night.parent!!.startsWith("android:Theme.Material"),
        )
        assertFalse(
            "the night base must not be the light family: ${night.parent}",
            night.parent!!.contains("Light"),
        )
        assertTrue(
            "the light base must be the light family: ${light.parent}",
            light.parent!!.contains("Light"),
        )
        // Bar icons flip with the window, or the status bar is invisible in one mode.
        assertEquals("false", night.items["android:windowLightStatusBar"])
        assertEquals("false", night.items["android:windowLightNavigationBar"])
        assertEquals("true", light.items["android:windowLightNavigationBar"])
        assertEquals(
            night.items["android:windowBackground"],
            light.items["android:windowBackground"],
        )
    }

    // --- every reference resolves ----------------------------------------------------------

    @Test
    fun everyThemeColourIsDefinedInBothConfigurations() {
        val referenced = (lightThemes.values + nightThemes.values)
            .flatMap { it.items.values }
            .filter { it.startsWith("@color/") }
            .map { it.removePrefix("@color/") }
            .toSet()
        assertTrue("no colour is referenced at all", referenced.isNotEmpty())
        for (colour in referenced) {
            assertTrue(
                "themes reference @color/$colour, which values/colors.xml does not define",
                colour in lightColours,
            )
        }
        for (colour in nightSwappedColours) {
            assertTrue(
                "the window colour $colour must be swapped by values-night/colors.xml",
                colour in nightColours,
            )
        }
        // The generated adaptive icon paints this one; it is not a window colour, so it only has a
        // default configuration.
        assertTrue("ic_launcher_background is missing", "ic_launcher_background" in lightColours)
    }

    @Test
    fun theManifestGivesEachActivityItsOwnTheme() {
        val application = firstElement(manifest, "application")
        assertEquals(
            "the application default must be the game theme, never a presentation theme",
            gameTheme,
            themeOf(application),
        )
        assertEquals(setupTheme, themeOf(activity("SetupActivity")))
        assertEquals(compatibilityTheme, themeOf(activity("CompatibilityActivity")))
        // The game names its theme explicitly instead of relying on inheritance: that is what keeps
        // a future change to the application default from reaching the SDL surface.
        assertEquals(gameTheme, themeOf(activity("NativeActivity")))
    }

    @Test
    fun theManifestReferencesOnlyResourcesThatExist() {
        val references = allAttributes(manifest.documentElement)
            .filter { it.startsWith("@") && !it.startsWith("@android:") && it != "@null" }
            .toSet()
        assertTrue("the manifest references no resources at all", references.isNotEmpty())
        for (reference in references) {
            val name = reference.substringAfter('/')
            val exists = when {
                reference.startsWith("@style/") -> lightThemes.containsKey(name)
                reference.startsWith("@string/") -> name in stringNames
                reference.startsWith("@color/") -> name in lightColours
                reference.startsWith("@mipmap/") -> mipmapExists(name)
                reference.startsWith("@xml/") -> res("xml", "$name.xml").isFile
                else -> true
            }
            assertTrue("the manifest references $reference, which nothing defines", exists)
        }
    }

    @Test
    fun noStyleIsDefinedTwiceInOneFile() {
        // stylesOf fails on a duplicate; running it again here states the intent.
        assertEquals(lightThemes.keys.size, stylesOf(res("values", "themes.xml")).keys.size)
        assertEquals(nightThemes.keys.size, stylesOf(res("values-night", "themes.xml")).keys.size)
    }

    // --- plumbing --------------------------------------------------------------------------

    private fun res(vararg path: String) = File(module, "src/main/res/" + path.joinToString("/"))

    private fun parse(file: File): Document {
        assertTrue("missing ${file.absolutePath}", file.isFile)
        val factory = DocumentBuilderFactory.newInstance()
        factory.isNamespaceAware = false
        return factory.newDocumentBuilder().parse(file)
    }

    private fun elements(doc: Document, tag: String): List<Element> {
        val nodes = doc.getElementsByTagName(tag)
        return (0 until nodes.length).map { nodes.item(it) as Element }
    }

    private fun stylesOf(file: File): Map<String, Style> {
        val styles = LinkedHashMap<String, Style>()
        for (style in elements(parse(file), "style")) {
            val name = style.getAttribute("name")
            val items = LinkedHashMap<String, String>()
            val children = style.childNodes
            for (index in 0 until children.length) {
                val child = children.item(index)
                if (child is Element && child.tagName == "item") {
                    items[child.getAttribute("name")] = child.textContent.trim()
                }
            }
            assertFalse("style $name is defined twice in ${file.name}", styles.containsKey(name))
            styles[name] = Style(style.getAttribute("parent").ifEmpty { null }, items)
        }
        return styles
    }

    private fun colourNames(file: File): Set<String> =
        elements(parse(file), "color").map { it.getAttribute("name") }.toSet()

    private fun namesOf(file: File, tag: String): Set<String> =
        elements(parse(file), tag).map { it.getAttribute("name") }.toSet()

    private fun requireStyle(styles: Map<String, Style>, name: String): Style {
        val style = styles[name]
        assertTrue("style $name is not defined", style != null)
        return style!!
    }

    private fun firstElement(doc: Document, tag: String): Element {
        val found = elements(doc, tag)
        assertTrue("no <$tag> in the manifest", found.isNotEmpty())
        return found.first()
    }

    private fun activity(name: String): Element {
        val found = elements(manifest, "activity").filter {
            it.getAttribute("android:name") == "io.github.olcayseygan.ZeroHourReforged.$name"
        }
        assertTrue("no <activity> for $name", found.isNotEmpty())
        return found.first()
    }

    private fun themeOf(element: Element): String {
        val theme = element.getAttribute("android:theme")
        assertTrue("no android:theme on <${element.tagName}>", theme.startsWith("@style/"))
        return theme.removePrefix("@style/")
    }

    private fun mipmapExists(name: String): Boolean =
        File(module, "src/main/res").listFiles()
            ?.filter { it.isDirectory && it.name.startsWith("mipmap") }
            ?.any { File(it, "$name.xml").isFile || File(it, "$name.png").isFile }
            ?: false

    private fun allAttributes(element: Element): List<String> {
        val values = mutableListOf<String>()
        val attributes = element.attributes
        for (index in 0 until attributes.length) {
            values.add(attributes.item(index).nodeValue)
        }
        val children = element.childNodes
        for (index in 0 until children.length) {
            val child = children.item(index)
            if (child is Element) values.addAll(allAttributes(child))
        }
        return values
    }
}

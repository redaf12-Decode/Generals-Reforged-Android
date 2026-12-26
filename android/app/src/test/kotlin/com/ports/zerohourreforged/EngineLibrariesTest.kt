/*
**      Command & Conquer Generals Zero Hour(tm)
**      Copyright 2025 Electronic Arts Inc.
**
**      This program is free software: you can redistribute it and/or modify
**      it under the terms of the GNU General Public License as published by
**      the Free Software Foundation, either version 3 of the License, or
**      (at your option) any later version.
**
**      This program is distributed in the hope that it will be useful,
**      but WITHOUT ANY WARRANTY; without even the implied warranty of
**      MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**      GNU General Public License for more details.
**
**      You should have received a copy of the GNU General Public License
**      along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

package com.ports.zerohourreforged

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.io.File
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

/**
 * The rule that decides whether this APK can start a game, run against zips the test builds.
 *
 * <p>[EngineLibraries.presentIn] takes a [File], so the "is the engine in this APK" question is
 * answered here against zips the test builds: no device, no installed APK, no native library. The
 * lightweight test build relies on this answer being "no" and the full build on it being "yes".
 *
 * <p>Robolectric only because the rule logs what it could not read; the assertions are about the
 * zip, not about Android.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class EngineLibrariesTest {

    @get:Rule
    val folder = TemporaryFolder()

    /** An APK is a zip; only the entry names matter to the rule. */
    private fun apk(vararg entries: String): File {
        // A fresh name per call: a test may ask about more than one APK, and TemporaryFolder.newFile
        // refuses a second file with the same name.
        val file = File.createTempFile("apk", ".apk", folder.root)
        ZipOutputStream(file.outputStream()).use { zip ->
            for (entry in entries) {
                zip.putNextEntry(ZipEntry(entry))
                zip.write(byteArrayOf(0))
                zip.closeEntry()
            }
        }
        return file
    }

    @Test
    fun aPackagedEngineIsReportedPresent() {
        val apk = apk("AndroidManifest.xml", "classes.dex", "lib/arm64-v8a/libgenerals.so")

        assertTrue(
            "lib/arm64-v8a/libgenerals.so is the engine; the APK must report it",
            EngineLibraries.presentIn(apk),
        )
    }

    @Test
    fun anApkWithoutNativeLibrariesReportsNoEngine() {
        // Exactly what the lightweight test APK contains.
        val apk = apk("AndroidManifest.xml", "classes.dex", "resources.arsc", "res/mipmap/ic_launcher.xml")

        assertFalse(
            "an APK with no lib/ entries cannot start the game",
            EngineLibraries.presentIn(apk),
        )
    }

    @Test
    fun anotherNativeLibraryIsNotTheEngine() {
        // The launcher's own Vulkan probe must not be mistaken for the engine.
        val apk = apk("lib/arm64-v8a/libgpuinfo.so", "lib/arm64-v8a/libc++_shared.so")

        assertFalse(
            "only libgenerals.so carries SDL_main and the game",
            EngineLibraries.presentIn(apk),
        )
    }

    @Test
    fun theAbiDirectoryIsNotHardCoded() {
        val apk = apk("lib/x86_64/libgenerals.so")

        assertTrue(
            "a differently named ABI directory still holds the engine",
            EngineLibraries.presentIn(apk),
        )
    }

    @Test
    fun aMissingFileIsNotAnEngine() {
        assertFalse(EngineLibraries.presentIn(File(folder.root, "absent.apk")))
        assertFalse(EngineLibraries.presentIn(null))
    }

    @Test
    fun theTestApkThisConfigurationBuildsHasNoEngineInsideIt() {
        // The artifact, not a zip the test made: what `ANDROID_TEST_BUILD=true` produces. Absent
        // when only the tests were run, so the assertion is skipped rather than guessed.
        val apk = File("build/outputs/apk/debug/app-debug.apk")
        assumeTrue("the debug APK has not been built", apk.isFile)

        assertFalse(
            "a lightweight test APK carries no libgenerals.so",
            EngineLibraries.presentIn(apk),
        )
    }

    @Test
    fun eachRendererHasItsOwnEngineLibrary() {
        assertEquals(
            "libgenerals.so",
            EngineLibraries.engineLibraryFileName(GraphicsBackendValue.VULKAN),
        )
        assertEquals(
            "libgenerals_gles.so",
            EngineLibraries.engineLibraryFileName(GraphicsBackendValue.GLES),
        )
        assertEquals("generals", EngineLibraries.engineLibraryBaseName(GraphicsBackendValue.VULKAN))
        assertEquals("generals_gles", EngineLibraries.engineLibraryBaseName(GraphicsBackendValue.GLES))
    }

    @Test
    fun aUnifiedApkCarriesBothEngines() {
        val apk = apk("lib/arm64-v8a/libgenerals.so", "lib/arm64-v8a/libgenerals_gles.so")
        assertTrue(EngineLibraries.presentIn(apk, EngineLibraries.ENGINE_LIBRARY))
        assertTrue(EngineLibraries.presentIn(apk, EngineLibraries.GLES_ENGINE_LIBRARY))

        // Each name is matched on its own: the GLES library is never mistaken for the Vulkan one.
        val glesOnly = apk("lib/arm64-v8a/libgenerals_gles.so")
        assertFalse(EngineLibraries.presentIn(glesOnly, EngineLibraries.ENGINE_LIBRARY))
        assertTrue(EngineLibraries.presentIn(glesOnly, EngineLibraries.GLES_ENGINE_LIBRARY))
    }

    @Test
    fun aFileThatIsNotAnApkIsNotAnEngine() {
        // An unreadable APK is answered "no engine", because the caller's response to that is a
        // message rather than a crash.
        val notAZip = folder.newFile("not-an-apk.apk").apply { writeText("this is not a zip") }

        assertFalse(EngineLibraries.presentIn(notAZip))
    }
}

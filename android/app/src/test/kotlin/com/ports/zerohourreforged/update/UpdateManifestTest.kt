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

package com.ports.zerohourreforged.update

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

/**
 * The update file, read the way the launcher reads it.
 *
 * <p>The fixture keeps the shape and the field names of the file the releases repository actually
 * publishes, because a test written against an invented shape would keep passing while every phone
 * showed nothing. The rest of the cases are the ways a hand-edited file goes wrong: a quoted number,
 * a fractional one, an address no browser should be handed, a body that is not JSON at all.
 */
@RunWith(RobolectricTestRunner::class)
class UpdateManifestTest {

    private val published = """
        {"versionCode": 10566, "versionName": "V1.3",
         "apkUrl": "https://github.com/eliaskhasib130-lang/elias-generals-releases/releases/download/V37/GeneralsZH-test-60Hz-run63.apk",
         "sha256": "EE65FD7AFB5027786FB9DCECBDDE3323148E58ACD572122E2695A48A68488F91",
         "notes": "V1.3 under test: online lobbies are back.",
         "notesAr": "V1.3 تحت الاختبار: غرف الأونلاين رجعت."}
    """.trimIndent()

    @Test
    fun thePublishedFileReadsIntoARelease() {
        val manifest = requireNotNull(UpdateManifestReader.read(published))

        assertEquals(10566L, manifest.versionCode)
        assertEquals("V1.3", manifest.versionName)
        assertEquals(
            "https://github.com/eliaskhasib130-lang/elias-generals-releases/releases/download/V37/GeneralsZH-test-60Hz-run63.apk",
            manifest.apkUrl,
        )
        // Kept lowercase so a digest can be compared without the file's capitalisation deciding.
        assertEquals(
            "ee65fd7afb5027786fb9dcecbdde3323148e58acd572122e2695a48a68488f91",
            manifest.sha256,
        )
        assertEquals("V1.3 under test: online lobbies are back.", manifest.notes)
        assertEquals("V1.3 تحت الاختبار: غرف الأونلاين رجعت.", manifest.notesAr)
    }

    @Test
    fun theArabicNotesAreUsedOnAnArabicScreenOnly() {
        val manifest = UpdateManifestReader.read(published)!!

        assertEquals(manifest.notesAr, manifest.notesFor(arabic = true))
        assertEquals(manifest.notes, manifest.notesFor(arabic = false))
    }

    @Test
    fun aReleaseWithoutAnArabicTranslationFallsBackToTheEnglishNotes() {
        val manifest = UpdateManifestReader.read(
            """{"versionCode":2,"apkUrl":"https://example.org/app.apk","notes":"Fixed."}""",
        )!!

        assertEquals("Fixed.", manifest.notesFor(arabic = true))
    }

    @Test
    fun aQuotedVersionCodeIsStillAVersionCode() {
        val manifest = UpdateManifestReader.read(
            """{"versionCode":"10566","apkUrl":"https://example.org/app.apk"}""",
        )

        assertEquals(10566L, manifest?.versionCode)
    }

    @Test
    fun aFractionalVersionCodeIsNotARelease() {
        // JSONObject hands 1.5 back as a Double, and truncating it would offer the release the phone
        // is already running.
        assertNull(
            UpdateManifestReader.read(
                """{"versionCode":1.5,"apkUrl":"https://example.org/app.apk"}""",
            ),
        )
    }

    @Test
    fun aVersionCodeThatIsNotPositiveIsNotARelease() {
        assertNull(UpdateManifestReader.read("""{"versionCode":0,"apkUrl":"https://example.org/app.apk"}"""))
        assertNull(UpdateManifestReader.read("""{"versionCode":-3,"apkUrl":"https://example.org/app.apk"}"""))
        assertNull(UpdateManifestReader.read("""{"versionCode":"soon","apkUrl":"https://example.org/app.apk"}"""))
        assertNull(UpdateManifestReader.read("""{"apkUrl":"https://example.org/app.apk"}"""))
    }

    @Test
    fun aDownloadAddressNoBrowserShouldOpenIsNotARelease() {
        assertNull(UpdateManifestReader.read("""{"versionCode":2}"""))
        assertNull(UpdateManifestReader.read("""{"versionCode":2,"apkUrl":"   "}"""))
        assertNull(UpdateManifestReader.read("""{"versionCode":2,"apkUrl":"file:///sdcard/app.apk"}"""))
        assertNull(UpdateManifestReader.read("""{"versionCode":2,"apkUrl":"intent://evil#Intent;end"}"""))
        assertNull(UpdateManifestReader.read("""{"versionCode":2,"apkUrl":"not an address"}"""))
    }

    @Test
    fun aBodyThatIsNotJsonIsNotARelease() {
        assertNull(UpdateManifestReader.read(""))
        assertNull(UpdateManifestReader.read("<html>404</html>"))
        assertNull(UpdateManifestReader.read("""["versionCode",2]"""))
    }

    @Test
    fun aReleaseWithoutANameIsNamedByItsVersionCode() {
        val manifest = UpdateManifestReader.read(
            """{"versionCode":10566,"apkUrl":"https://example.org/app.apk"}""",
        )

        assertEquals("10566", manifest?.versionName)
    }

    @Test
    fun fieldsThisLauncherDoesNotKnowYetAreIgnored() {
        val manifest = UpdateManifestReader.read(
            """{"versionCode":3,"apkUrl":"https://example.org/app.apk","sizeBytes":81234567,
               "minAndroid":34,"publishedAt":"2026-12-24"}""",
        )

        assertEquals(3L, manifest?.versionCode)
    }
}

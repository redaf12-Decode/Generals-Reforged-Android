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

import com.ports.zerohourreforged.online.LocalService
import com.ports.zerohourreforged.online.UrlConnectionTransport
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import java.net.URI

/**
 * The check itself, against a real socket.
 *
 * <p>The release file is served by the test's own HTTP/1.1 responder on the loopback interface, so
 * what is under test is the request the launcher puts on the wire and the answer it reads back -
 * not a mock of either. What is asserted is the decision, which is the whole point of the class: a
 * greater `versionCode` is offered, an equal or smaller one is not, and every way the file can fail
 * to arrive is a value rather than an exception the screen would have to survive.
 */
@RunWith(RobolectricTestRunner::class)
class UpdateCheckerTest {

    private val service = LocalService()

    private val published = """
        {"versionCode":10566,"versionName":"V1.3","apkUrl":"https://example.org/Generals.apk",
         "notes":"Online lobbies are back.","notesAr":"غرف الأونلاين رجعت."}
    """.trimIndent()

    private fun checker(installed: Long = 1L) = UpdateChecker(
        transport = UrlConnectionTransport(connectTimeoutMillis = 2_000, readTimeoutMillis = 2_000),
        url = "${service.base}/update.json",
        installedVersionCode = installed,
    )

    @Test
    fun aNewerReleaseIsOfferedWithWhatTheFileSays() {
        service.reply("update.json", published)

        val answer = checker().check()

        assertTrue("expected the release, got $answer", answer is UpdateCheck.Available)
        val available = answer as UpdateCheck.Available
        assertEquals(10566L, available.manifest.versionCode)
        assertEquals("V1.3", available.manifest.versionName)
        assertEquals("https://example.org/Generals.apk", available.manifest.apkUrl)
        // The file's own text comes back with the release, so it can be kept and drawn again.
        assertEquals(published, available.body)
        assertEquals("update.json", service.seen.single().path)
    }

    @Test
    fun theInstalledReleaseIsNotOffered() {
        service.reply("update.json", published)

        assertEquals(UpdateCheck.UpToDate, checker(installed = 10566L).check())
    }

    @Test
    fun aReleaseOlderThanTheInstalledOneIsNotOffered() {
        service.reply("update.json", published)

        assertEquals(UpdateCheck.UpToDate, checker(installed = 20000L).check())
    }

    @Test
    fun aFileThatIsNotThereIsAFailureRatherThanAnException() {
        // LocalService answers 404 for a path nothing was published on.
        val answer = checker().check()

        assertTrue("expected a failure, got $answer", answer is UpdateCheck.Failed)
        assertTrue((answer as UpdateCheck.Failed).reason.contains("404"))
    }

    @Test
    fun aBodyThatIsNotAReleaseIsAFailure() {
        service.reply("update.json", "<html>the page moved</html>")

        assertTrue(checker().check() is UpdateCheck.Failed)
    }

    @Test
    fun aFileWithNoDownloadAddressIsAFailure() {
        service.reply("update.json", """{"versionCode":10566,"versionName":"V1.3"}""")

        assertTrue(checker().check() is UpdateCheck.Failed)
    }

    @Test
    fun theDefaultReleaseFileIsTheProjectsOwnReleasesRepository() {
        // Every installed phone reads this one address, so it must be the repository the APKs are
        // published to and not a fork's copy of the file.
        val url = URI(UpdateSource.DEFAULT_URL)

        assertEquals("https", url.scheme)
        assertEquals("raw.githubusercontent.com", url.host)
        assertTrue(
            "the release file must come from the project's releases repository, was $url",
            url.path.startsWith("/RedaF12/Generals--Reforged--Releases/"),
        )
        assertTrue("expected a JSON file, was $url", url.path.endsWith(".json"))
    }

    @Test
    fun aServerThatIsNotThereIsAFailure() {
        val gone = LocalService()
        val answer = UpdateChecker(
            transport = UrlConnectionTransport(connectTimeoutMillis = 2_000, readTimeoutMillis = 2_000),
            url = "${gone.base}/update.json",
            installedVersionCode = 1L,
        ).check()
        gone.close()

        assertTrue("expected a failure, got $answer", answer is UpdateCheck.Failed)
    }
}

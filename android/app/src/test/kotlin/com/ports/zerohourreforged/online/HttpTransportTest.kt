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

package com.ports.zerohourreforged.online

import org.junit.Assert.assertEquals
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.BufferedInputStream
import java.io.IOException
import java.io.InputStream
import java.net.InetAddress
import java.net.ServerSocket
import java.net.Socket

/**
 * The client's own transport, against a real socket.
 *
 * <p>The service is a hand-written HTTP/1.1 responder on the loopback interface, so what is under
 * test is the request the transport actually puts on the wire and the answer it actually reads
 * back - not a mock of either.  A hundred lines of request parsing is cheaper than the dependency a
 * server library would add to the only test sources in the module.
 */
class HttpTransportTest {

    private val service = LocalService()
    private val transport = UrlConnectionTransport(connectTimeoutMillis = 2_000, readTimeoutMillis = 2_000)

    @Test
    fun aRequestPutsItsMethodItsHeadersAndItsBodyOnTheWire() {
        service.reply("CheckLogin", """{"result":0}""")

        transport.post(
            url = "${service.base}/CheckLogin",
            body = """{"code":"ABC"}""",
            headers = mapOf("Authorization" to "Bearer token"),
        )

        val seen = service.seen.single()
        assertEquals("POST", seen.method)
        assertEquals("CheckLogin", seen.path)
        assertEquals("Bearer token", seen.authorization)
        assertEquals("""{"code":"ABC"}""", seen.body)
    }

    @Test
    fun theAnswerComesBackWithItsStatusAndItsWholeBody() {
        service.reply("MOTD", """{"MOTD":"Maintenance at 20:00 UTC"}""")

        val answer = transport.get("${service.base}/MOTD")

        assertEquals(200, answer.status)
        assertEquals("""{"MOTD":"Maintenance at 20:00 UTC"}""", answer.body)
    }

    @Test
    fun anErrorAnswerKeepsTheServicesOwnExplanation() {
        service.reply("Lobbies", """{"error":"maintenance"}""", status = 503)

        val answer = transport.get("${service.base}/Lobbies")

        assertEquals(503, answer.status)
        assertEquals("""{"error":"maintenance"}""", answer.body)
    }

    @Test
    fun aClosedPortIsAnIoFailureTheCallerCanReport() {
        val closed = LocalService()
        val url = "${closed.base}/Rooms"
        closed.close()

        assertThrows(IOException::class.java) { transport.get(url) }
    }

    @Test
    fun anAddressThatIsNotAUrlIsAnIoFailureRatherThanACrash() {
        assertThrows(IOException::class.java) { transport.get("not a url") }
    }
}

/**
 * A minimal HTTP/1.1 service on the loopback interface, answering from a table of canned replies.
 *
 * <p>Every reply closes the connection, so a reused client connection can never read the previous
 * answer.
 */
internal class LocalService : AutoCloseable {

    data class Reply(val status: Int, val body: String)

    data class Seen(
        val method: String,
        val path: String,
        val authorization: String?,
        val body: String,
    )

    private val socket = ServerSocket(0, 16, InetAddress.getByName("127.0.0.1"))
    private val replies = HashMap<String, Reply>()

    val seen = ArrayList<Seen>()

    val base: String
        get() = "http://127.0.0.1:${socket.localPort}/contract/3"

    init {
        kotlin.concurrent.thread(isDaemon = true, name = "local-service") { acceptLoop() }
    }

    fun reply(path: String, body: String, status: Int = 200) {
        replies[path] = Reply(status, body)
    }

    override fun close() {
        socket.close()
    }

    private fun acceptLoop() {
        while (!socket.isClosed) {
            val client = try {
                socket.accept()
            } catch (_: IOException) {
                return
            }
            try {
                client.use { serve(it) }
            } catch (_: IOException) {
                // A client that hung up is not a test failure; the next request is what matters.
            }
        }
    }

    private fun serve(client: Socket) {
        val input = BufferedInputStream(client.getInputStream())
        val requestLine = readLine(input) ?: return
        val parts = requestLine.split(' ')
        if (parts.size < 2) return
        val method = parts[0]
        val path = parts[1].substringBefore('?').substringAfterLast('/')

        val headers = HashMap<String, String>()
        while (true) {
            val line = readLine(input) ?: break
            if (line.isEmpty()) break
            val colon = line.indexOf(':')
            if (colon > 0) {
                headers[line.substring(0, colon).trim().lowercase()] = line.substring(colon + 1).trim()
            }
        }
        val length = headers["content-length"]?.toIntOrNull() ?: 0
        val body = if (length > 0) {
            val bytes = ByteArray(length)
            readFully(input, bytes)
            String(bytes, Charsets.UTF_8)
        } else {
            ""
        }
        synchronized(seen) {
            seen.add(Seen(method, path, headers["authorization"], body))
        }

        val reply = replies[path] ?: Reply(404, """{"error":"no such endpoint"}""")
        val payload = reply.body.toByteArray(Charsets.UTF_8)
        val out = client.getOutputStream()
        out.write(
            (
                "HTTP/1.1 ${reply.status} X\r\n" +
                    "Content-Type: application/json\r\n" +
                    "Content-Length: ${payload.size}\r\n" +
                    "Connection: close\r\n\r\n"
                ).toByteArray(Charsets.UTF_8),
        )
        out.write(payload)
        out.flush()
    }

    private fun readLine(input: InputStream): String? {
        val builder = StringBuilder()
        while (true) {
            val byte = input.read()
            if (byte < 0) return if (builder.isEmpty()) null else builder.toString()
            val char = byte.toChar()
            if (char == '\n') return builder.toString()
            if (char != '\r') builder.append(char)
        }
    }

    private fun readFully(input: InputStream, bytes: ByteArray) {
        var read = 0
        while (read < bytes.size) {
            val count = input.read(bytes, read, bytes.size - read)
            if (count < 0) return
            read += count
        }
    }
}

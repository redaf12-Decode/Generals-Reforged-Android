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

import java.io.IOException
import java.net.HttpURLConnection
import java.net.URI
import java.net.URL

/** One HTTP exchange, reduced to what this client reads: a status and a body. */
internal data class HttpResponse(val status: Int, val body: String)

/**
 * The two requests the service is called with.
 *
 * <p>An interface rather than direct use of [HttpURLConnection] so the tests can put a real local
 * server behind the real client: the parsing, the status handling and the timings are then
 * exercised end to end, and only the socket is substituted.
 */
internal interface HttpTransport {
    @Throws(IOException::class)
    fun get(url: String, headers: Map<String, String> = emptyMap()): HttpResponse

    @Throws(IOException::class)
    fun post(url: String, body: String, headers: Map<String, String> = emptyMap()): HttpResponse
}

/**
 * [HttpTransport] over the platform's own client.
 *
 * <p>No third-party HTTP stack: the launcher already ships without one, and the calls here are four
 * small JSON requests made when a player opens a page.  Timeouts are short on purpose - a page that
 * waits twenty seconds to say "unreachable" has already failed the player.
 */
internal class UrlConnectionTransport(
    private val connectTimeoutMillis: Int = 8_000,
    private val readTimeoutMillis: Int = 12_000,
    private val userAgent: String = "ZeroHourReforged-Android",
) : HttpTransport {

    override fun get(url: String, headers: Map<String, String>): HttpResponse =
        send("GET", url, null, headers)

    override fun post(url: String, body: String, headers: Map<String, String>): HttpResponse =
        send("POST", url, body, headers)

    private fun send(
        method: String,
        url: String,
        body: String?,
        headers: Map<String, String>,
    ): HttpResponse {
        val target: URL = try {
            URI(url).toURL()
        } catch (e: Exception) {
            throw IOException("not a URL: $url", e)
        }
        val connection = (target.openConnection() as HttpURLConnection).apply {
            requestMethod = method
            connectTimeout = connectTimeoutMillis
            readTimeout = readTimeoutMillis
            instanceFollowRedirects = true
            setRequestProperty("Accept", "application/json")
            setRequestProperty("User-Agent", userAgent)
        }
        try {
            headers.forEach { (name, value) -> connection.setRequestProperty(name, value) }
            if (body != null) {
                val bytes = body.toByteArray(Charsets.UTF_8)
                connection.doOutput = true
                connection.setRequestProperty("Content-Type", "application/json")
                connection.setFixedLengthStreamingMode(bytes.size)
                connection.outputStream.use { it.write(bytes) }
            }
            val status = connection.responseCode
            // An error body is the service's own explanation and is what the page shows, so it is
            // read rather than discarded.
            val stream = if (status >= 400) connection.errorStream else connection.inputStream
            val text = stream?.use { it.readBytes().toString(Charsets.UTF_8) }.orEmpty()
            return HttpResponse(status, text)
        } finally {
            connection.disconnect()
        }
    }
}

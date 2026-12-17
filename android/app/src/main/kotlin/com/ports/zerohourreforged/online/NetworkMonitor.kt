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

import android.content.Context
import android.net.ConnectivityManager
import android.net.Network
import android.net.NetworkCapabilities
import android.net.wifi.WifiManager
import android.telephony.TelephonyManager
import android.util.Log

/**
 * The phone's own connection: which radio is carrying it, and how good that radio is.
 *
 * <p>Read through [ConnectivityManager]'s default-network callback, so a switch from Wi-Fi to
 * cellular while the page is open is shown as it happens instead of at the next refresh.  The page
 * registers this only while it is on screen ([start] and [stop]), because a network callback that
 * outlives the screen is a wake-up the player never asked for.
 *
 * <p>Nothing here asks for a permission the manifest does not already declare.  Where the platform
 * guards a value - the cellular generation needs `READ_PHONE_STATE` from API 30 - the field is
 * reported as absent rather than the whole reading failing, so a phone that refuses one number
 * still shows the other nine.
 */
internal class NetworkMonitor(
    private val context: Context,
    private val onChanged: (NetworkSnapshot) -> Unit,
) {

    private val connectivity: ConnectivityManager? =
        context.getSystemService(ConnectivityManager::class.java)

    private var registered: ConnectivityManager.NetworkCallback? = null

    /** Registers the callback, and publishes the current reading once immediately. */
    fun start() {
        if (registered != null) return
        val callback = object : ConnectivityManager.NetworkCallback() {
            override fun onAvailable(network: Network) = publish()

            override fun onLost(network: Network) = publish()

            override fun onCapabilitiesChanged(
                network: Network,
                networkCapabilities: NetworkCapabilities,
            ) = publish()
        }
        try {
            connectivity?.registerDefaultNetworkCallback(callback)
            registered = callback
        } catch (e: Exception) {
            // A device with no ConnectivityManager, or a registration the platform refuses: the
            // page then shows the last reading it had instead of failing to open.
            Log.w(TAG, "network callback not registered", e)
        }
        publish()
    }

    fun stop() {
        val callback = registered ?: return
        registered = null
        try {
            connectivity?.unregisterNetworkCallback(callback)
        } catch (e: Exception) {
            Log.w(TAG, "network callback not unregistered", e)
        }
    }

    /** The current reading, taken now; safe to call from any thread. */
    fun read(): NetworkSnapshot = snapshot()

    private fun publish() {
        onChanged(snapshot())
    }

    private fun snapshot(): NetworkSnapshot {
        val manager = connectivity ?: return NetworkSnapshot()
        val network = try {
            manager.activeNetwork
        } catch (e: Exception) {
            Log.w(TAG, "active network unreadable", e)
            return NetworkSnapshot()
        } ?: return NetworkSnapshot()
        val capabilities = try {
            manager.getNetworkCapabilities(network)
        } catch (e: Exception) {
            Log.w(TAG, "network capabilities unreadable", e)
            return NetworkSnapshot()
        } ?: return NetworkSnapshot()

        val kind = NetworkFormat.kindFor(
            wifi = capabilities.hasTransport(NetworkCapabilities.TRANSPORT_WIFI),
            cellular = capabilities.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR),
            ethernet = capabilities.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET),
            vpn = capabilities.hasTransport(NetworkCapabilities.TRANSPORT_VPN),
        )
        val wifi = if (kind == NetworkKind.WIFI) wifiDetails() else null
        val cellular = if (kind == NetworkKind.CELLULAR) cellularDetails() else null
        return NetworkSnapshot(
            kind = kind,
            validated = capabilities.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED),
            metered = !capabilities.hasCapability(NetworkCapabilities.NET_CAPABILITY_NOT_METERED),
            downstreamKbps = capabilities.linkDownstreamBandwidthKbps,
            upstreamKbps = capabilities.linkUpstreamBandwidthKbps,
            wifiRssiDbm = wifi?.first,
            wifiLinkMbps = wifi?.second,
            cellularGeneration = cellular?.first,
            cellularDbm = cellular?.second,
        )
    }

    private fun wifiDetails(): Pair<Int?, Int?>? {
        val manager = try {
            context.applicationContext.getSystemService(WifiManager::class.java)
        } catch (e: Exception) {
            Log.w(TAG, "wifi manager unavailable", e)
            return null
        } ?: return null
        return try {
            @Suppress("DEPRECATION")
            val info = manager.connectionInfo ?: return null
            @Suppress("DEPRECATION")
            val rssi = info.rssi.takeIf { it in -126..0 }
            @Suppress("DEPRECATION")
            val link = info.linkSpeed.takeIf { it > 0 }
            rssi to link
        } catch (e: Exception) {
            Log.w(TAG, "wifi details unreadable", e)
            null
        }
    }

    private fun cellularDetails(): Pair<String?, Int?>? {
        val manager = try {
            context.applicationContext.getSystemService(TelephonyManager::class.java)
        } catch (e: Exception) {
            Log.w(TAG, "telephony manager unavailable", e)
            return null
        } ?: return null
        val generation = try {
            NetworkFormat.generationFor(manager.dataNetworkType)
        } catch (e: SecurityException) {
            // READ_PHONE_STATE is not declared and is not worth asking for: a generation label is
            // not a reason to make a player hand over phone state.
            null
        } catch (e: Exception) {
            Log.w(TAG, "network type unreadable", e)
            null
        }
        val dbm = try {
            manager.signalStrength?.cellSignalStrengths?.firstOrNull()?.dbm
        } catch (e: Exception) {
            null
        }
        return generation to dbm
    }

    private companion object {
        const val TAG = "GeneralsAndroid"
    }
}

/** The readings that are a rule rather than a call into the platform, kept where a test can reach them. */
internal object NetworkFormat {

    fun kindFor(wifi: Boolean, cellular: Boolean, ethernet: Boolean, vpn: Boolean): NetworkKind = when {
        wifi -> NetworkKind.WIFI
        cellular -> NetworkKind.CELLULAR
        ethernet -> NetworkKind.ETHERNET
        vpn -> NetworkKind.VPN
        else -> NetworkKind.OTHER
    }

    /**
     * A generation label for a `TelephonyManager` network type, or null when the type says nothing
     * useful.
     *
     * <p>The numbers are the platform's published `NETWORK_TYPE_*` values, repeated here rather than
     * referenced: a constant read from the stub `android.jar` in a host test is zero, and a rule
     * that answers "2G" for every input on the build host is not a rule that has been checked.
     */
    fun generationFor(networkType: Int): String? = when (networkType) {
        TYPE_GPRS, TYPE_EDGE, TYPE_GSM, TYPE_CDMA, TYPE_1XRTT -> "2G"
        TYPE_UMTS, TYPE_EVDO_0, TYPE_EVDO_A, TYPE_EVDO_B, TYPE_EHRPD, TYPE_HSDPA, TYPE_HSUPA,
        TYPE_HSPA, TYPE_HSPAP, TYPE_IDEN, TYPE_TD_SCDMA,
        -> "3G"
        TYPE_LTE, TYPE_LTE_CA -> "4G"
        TYPE_NR -> "5G"
        else -> null
    }

    /** Kilobits per second as a player reads them: Mbit/s above a megabit, kbit/s below. */
    fun bandwidth(kbps: Int): String = when {
        kbps <= 0 -> ""
        kbps >= 1_000 -> String.format(java.util.Locale.US, "%.1f Mbit/s", kbps / 1_000.0)
        else -> "$kbps kbit/s"
    }

    // TelephonyManager.NETWORK_TYPE_*, by value. See generationFor.
    private const val TYPE_GPRS = 1
    private const val TYPE_EDGE = 2
    private const val TYPE_UMTS = 3
    private const val TYPE_CDMA = 4
    private const val TYPE_EVDO_0 = 5
    private const val TYPE_EVDO_A = 6
    private const val TYPE_1XRTT = 7
    private const val TYPE_HSDPA = 8
    private const val TYPE_HSUPA = 9
    private const val TYPE_HSPA = 10
    private const val TYPE_IDEN = 11
    private const val TYPE_EVDO_B = 12
    private const val TYPE_LTE = 13
    private const val TYPE_EHRPD = 14
    private const val TYPE_HSPAP = 15
    private const val TYPE_GSM = 16
    private const val TYPE_TD_SCDMA = 17
    private const val TYPE_LTE_CA = 19
    private const val TYPE_NR = 20
}

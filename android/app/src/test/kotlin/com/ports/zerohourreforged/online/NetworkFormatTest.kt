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
import org.junit.Assert.assertNull
import org.junit.Test

/**
 * The parts of the network reading that are a rule rather than a call into the platform.
 *
 * <p>Written against the platform's published `NETWORK_TYPE_*` numbers rather than against
 * `TelephonyManager`'s constants: on the build host those constants come from the stub `android.jar`
 * and are zero, so a test that read them would agree with an implementation that answered the same
 * thing for every input.
 */
class NetworkFormatTest {

    @Test
    fun theRadioIsNamedInTheOrderThePlatformReportsIt() {
        assertEquals(NetworkKind.WIFI, NetworkFormat.kindFor(wifi = true, cellular = true, ethernet = false, vpn = false))
        assertEquals(NetworkKind.CELLULAR, NetworkFormat.kindFor(wifi = false, cellular = true, ethernet = true, vpn = false))
        assertEquals(NetworkKind.ETHERNET, NetworkFormat.kindFor(wifi = false, cellular = false, ethernet = true, vpn = true))
        assertEquals(NetworkKind.VPN, NetworkFormat.kindFor(wifi = false, cellular = false, ethernet = false, vpn = true))
        assertEquals(NetworkKind.OTHER, NetworkFormat.kindFor(wifi = false, cellular = false, ethernet = false, vpn = false))
    }

    @Test
    fun theGenerationIsTheOneTheNetworkTypeNames() {
        assertEquals("2G", NetworkFormat.generationFor(2)) // EDGE
        assertEquals("2G", NetworkFormat.generationFor(16)) // GSM
        assertEquals("3G", NetworkFormat.generationFor(3)) // UMTS
        assertEquals("3G", NetworkFormat.generationFor(15)) // HSPAP
        assertEquals("4G", NetworkFormat.generationFor(13)) // LTE
        assertEquals("4G", NetworkFormat.generationFor(19)) // LTE_CA
        assertEquals("5G", NetworkFormat.generationFor(20)) // NR
        assertNull(NetworkFormat.generationFor(0)) // unknown
        assertNull(NetworkFormat.generationFor(18)) // IWLAN: not a generation
    }

    @Test
    fun bandwidthIsMegabitsAboveOneAndKilobitsBelow() {
        assertEquals("", NetworkFormat.bandwidth(0))
        assertEquals("", NetworkFormat.bandwidth(-1))
        assertEquals("512 kbit/s", NetworkFormat.bandwidth(512))
        assertEquals("1.5 Mbit/s", NetworkFormat.bandwidth(1_500))
        assertEquals("42.0 Mbit/s", NetworkFormat.bandwidth(42_000))
    }
}

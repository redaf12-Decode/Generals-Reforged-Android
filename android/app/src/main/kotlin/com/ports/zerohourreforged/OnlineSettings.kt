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

import android.content.Context
import com.ports.zerohourreforged.online.OnlineAccountStore

/**
 * The online settings the game process needs, read from Java.
 *
 * <p>The same shape as [GraphicsSettings]: the launcher writes a value, and [NativeActivity] reads
 * it once, before the engine starts, and hands it to the native side as an environment variable.
 * The engine's online client reads `ZHR_ONLINE_API` and `ZHR_ONLINE_LOGIN` from its environment and
 * does nothing at all when they are unset, so these two calls are what make the address a player
 * typed on the Online page the address the game uses - instead of a value only a build machine can
 * set.
 *
 * <p>An object rather than a class because there is nothing to hold: the value lives in the
 * preferences the store owns, and every call re-reads it.
 */
object OnlineSettings {

    /** The lobby service address the engine should use, or "" for none. */
    @JvmStatic
    fun apiBase(context: Context): String = OnlineAccountStore(context).apiBase()

    /** The page a player signs in on, or "" for the service's own root. */
    @JvmStatic
    fun signInPage(context: Context): String = OnlineAccountStore(context).signInPage()
}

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
 * <p>The same shape as [GraphicsSettings]: [NativeActivity] reads these once, before the engine
 * starts, and hands them to the native side as `ZHR_ONLINE_API` and `ZHR_ONLINE_LOGIN` - the
 * variables the engine's own online client reads.  Both come from the same place the launcher's
 * Online page calls ([OnlineAccountStore]), which is the reference client's service, so the game
 * and the launcher can never end up on two different services.
 *
 * <p>An object rather than a class because there is nothing to hold: every call asks the store.
 */
object OnlineSettings {

    /** The lobby service address the engine should use, or "" for none. */
    @JvmStatic
    fun apiBase(context: Context): String = OnlineAccountStore(context).apiBase()

    /** The page a player signs in on, or "" for the service's own root. */
    @JvmStatic
    fun signInPage(context: Context): String = OnlineAccountStore(context).signInPage()
}

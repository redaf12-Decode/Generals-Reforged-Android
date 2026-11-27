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

package io.github.olcayseygan.ZeroHourReforged

import android.content.Context
import android.view.View
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/** The persisted language choice and the resource/layout direction it produces. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class LanguagePreferenceTest {

    private lateinit var context: Context

    @Before
    fun setUp() {
        context = RuntimeEnvironment.getApplication()
        context.getSharedPreferences("launcher_language", Context.MODE_PRIVATE)
            .edit().clear().commit()
    }

    @After
    fun tearDown() {
        context.getSharedPreferences("launcher_language", Context.MODE_PRIVATE)
            .edit().clear().commit()
    }

    @Test
    fun `the default is the system language, not a forced locale`() {
        assertEquals(AppLanguage.SYSTEM, AppLanguage.current(context))
        assertEquals(context, AppLanguage.wrap(context))
    }

    @Test
    fun `an explicit choice is persisted`() {
        AppLanguage.set(context, AppLanguage.ARABIC)
        assertEquals(AppLanguage.ARABIC, AppLanguage.current(context))
        AppLanguage.set(context, AppLanguage.ENGLISH)
        assertEquals(AppLanguage.ENGLISH, AppLanguage.current(context))
    }

    @Test
    fun `Arabic wraps the context with Arabic resources and RTL`() {
        AppLanguage.set(context, AppLanguage.ARABIC)
        val wrapped = AppLanguage.wrap(context)
        assertEquals("اللغة", wrapped.getString(R.string.language_title))
        assertEquals(
            View.LAYOUT_DIRECTION_RTL,
            wrapped.resources.configuration.layoutDirection,
        )
    }

    @Test
    fun `English remains available as the fallback`() {
        AppLanguage.set(context, AppLanguage.ENGLISH)
        val wrapped = AppLanguage.wrap(context)
        assertEquals("Language", wrapped.getString(R.string.language_title))
        assertEquals(
            View.LAYOUT_DIRECTION_LTR,
            wrapped.resources.configuration.layoutDirection,
        )
        assertTrue(wrapped.resources.configuration.locales[0].language == "en")
    }
}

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

package com.ports.zerohourreforged.ui.theme

/**
 * How the launcher's controls are finished.
 *
 * <p>[STANDARD] is the solid Material surface the launcher has always drawn: a filled gold primary
 * action and tone-separated cards. [LIQUID_GLASS] replaces the fill with a translucent pane, a
 * bright rim and a specular sheen, which reads as a sheet of glass over the background while
 * keeping the same layout, labels and touch targets.
 *
 * <p>[BATTLE_FOOTAGE] is the reference launcher's finish: the cards are translucent panes edged in
 * its blue line and the actions are keys with a lit cyan edge, instead of the solid surface's fill.
 *
 * <p>The style decides the controls only. The footage itself is the backdrop - `battleBackdrop` in
 * `AppearanceStore`, on by default - and it plays behind all three styles and in either mode, so the
 * player can have the video with the plain surface, with the glass or with the blue-line keys.
 *
 * <p>Deliberately a plain Kotlin enum with no Android or Compose types: [storageValue] and
 * [fromStorage] are the whole rule, and `AppearanceAndToneTest` runs them on the host JVM.
 */
enum class ThemeStyle {
    STANDARD,
    LIQUID_GLASS,
    BATTLE_FOOTAGE;

    /** The value to persist: the constant's name, so a renamed constant is a visible diff. */
    fun storageValue(): String = name

    companion object {
        /** The default before the player has chosen: the solid surface. */
        val DEFAULT = STANDARD

        /**
         * Parses a stored value, falling back to [DEFAULT] for anything unrecognised.
         *
         * <p>A stored value can be stale - written by a build with a different set of styles - so an
         * unknown string must not throw and must not leave the launcher without a style.
         */
        fun fromStorage(value: String?): ThemeStyle =
            entries.firstOrNull { it.name == value } ?: DEFAULT
    }
}

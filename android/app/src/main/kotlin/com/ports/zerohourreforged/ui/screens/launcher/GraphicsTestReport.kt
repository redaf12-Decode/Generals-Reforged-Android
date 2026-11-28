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

package com.ports.zerohourreforged.ui.screens.launcher

/**
 * One backend's last test, as the launcher draws it.
 *
 * <p>The probe writes a plain-text report whose first line is the verdict word (`PASS`, `FAIL` or
 * `UNSUPPORTED`) followed by its own `key: value` lines, so the verdict is read from that word and
 * never inferred from whether a file exists: a report that failed to arrive is [NOT_TESTED] only
 * when the player has not asked for one, and [FAILED] once the Activity has recorded the missing
 * report as a failure.
 */
internal enum class GraphicsTestVerdict {
    /** No report has been stored for this backend. */
    NOT_TESTED,

    /** A test is running right now; the previous report is not drawn. */
    TESTING,

    /** The backend initialised, drew and presented a frame. */
    PASSED,

    /** The backend was tried and failed at the stage [graphicsTestDetail] names. */
    FAILED,

    /** The device cannot run this backend at all, as opposed to failing one attempt. */
    UNSUPPORTED,
}

/** The verdict of [report], or [GraphicsTestVerdict.NOT_TESTED] when there is none. */
internal fun graphicsTestVerdict(report: String?): GraphicsTestVerdict {
    val first = report?.lineSequence()?.firstOrNull()?.trim()?.uppercase() ?: return GraphicsTestVerdict.NOT_TESTED
    return when (first) {
        "PASS" -> GraphicsTestVerdict.PASSED
        "FAIL" -> GraphicsTestVerdict.FAILED
        "UNSUPPORTED" -> GraphicsTestVerdict.UNSUPPORTED
        else -> GraphicsTestVerdict.NOT_TESTED
    }
}

/**
 * What the report actually says, for the line under the verdict.
 *
 * <p>The verdict word is dropped because the badge already says it; the rest is kept verbatim, which
 * means a pass shows the renderer's name and version and a failure shows the stage and the driver's
 * own error. Never a summary the launcher made up.
 */
internal fun graphicsTestDetail(report: String?): String? {
    val lines = report?.lines()?.drop(1)?.map { it.trim() }?.filter { it.isNotEmpty() } ?: return null
    if (lines.isEmpty()) {
        return null
    }
    return lines.joinToString("\n")
}

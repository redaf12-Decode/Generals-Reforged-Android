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

import android.graphics.RectF
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/**
 * The button shapes: one geometry for drawing and for hit-testing.
 *
 * <p>A button that is drawn as a circle and touched as a square is the bug this file exists to
 * prevent, so every case here checks the same [TouchButtonShape.contains] the touch path calls
 * against the same path [TouchButtonShape.buildPath] draws.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class TouchButtonShapeTest {

    private val rect = RectF(100f, 100f, 200f, 200f)

    private fun contains(shape: Int, x: Float, y: Float, polygon: Int = TouchButtonShape.POLY_HEXAGON) =
        TouchButtonShape.contains(shape, polygon, 12f, rect, x, y)

    @Test
    fun aRectangleContainsItsCorners() {
        assertTrue(contains(TouchButtonShape.RECTANGLE, 100f, 100f))
        assertTrue(contains(TouchButtonShape.RECTANGLE, 199.5f, 199.5f))
        assertFalse(contains(TouchButtonShape.RECTANGLE, 99f, 150f))
        assertFalse(contains(TouchButtonShape.RECTANGLE, 150f, 201f))
    }

    @Test
    fun aRoundedRectangleRejectsTheCornerItDoesNotDraw() {
        // The rounded corner is 12 px; the very corner is outside the arc but the edge midpoints
        // are inside, which is the difference between this shape and a plain rectangle.
        assertFalse(contains(TouchButtonShape.ROUNDED, 100.5f, 100.5f))
        assertTrue(contains(TouchButtonShape.ROUNDED, 150f, 100.5f))
        assertTrue(contains(TouchButtonShape.ROUNDED, 150f, 150f))
    }

    @Test
    fun aCircleRejectsTheBoxCornersItDoesNotDraw() {
        assertTrue(contains(TouchButtonShape.CIRCLE, 150f, 150f))
        assertTrue(contains(TouchButtonShape.CIRCLE, 150f, 101f))
        assertFalse("a circle does not reach its bounding box's corner", contains(TouchButtonShape.CIRCLE, 103f, 103f))
    }

    @Test
    fun anOvalIsAnEllipseOfItsOwnBox() {
        val wide = RectF(100f, 120f, 300f, 180f)
        assertTrue(TouchButtonShape.contains(TouchButtonShape.OVAL, 0, 0f, wide, 200f, 150f))
        assertTrue(TouchButtonShape.contains(TouchButtonShape.OVAL, 0, 0f, wide, 101f, 150f))
        assertFalse(TouchButtonShape.contains(TouchButtonShape.OVAL, 0, 0f, wide, 101f, 121f))
    }

    @Test
    fun everyPolygonContainsItsCentreAndRejectsTheBoxCorner() {
        val polygons = intArrayOf(
            TouchButtonShape.POLY_TRIANGLE,
            TouchButtonShape.POLY_PENTAGON,
            TouchButtonShape.POLY_HEXAGON,
            TouchButtonShape.POLY_OCTAGON,
        )
        for (polygon in polygons) {
            assertTrue("centre of polygon $polygon", contains(TouchButtonShape.POLYGON, 150f, 150f, polygon))
            assertFalse("corner of polygon $polygon", contains(TouchButtonShape.POLYGON, 101f, 101f, polygon))
        }
    }

    @Test
    fun aTriangleIsNarrowerAtTheTopThanAtTheBase() {
        // The apex is the box's top edge and the base sits on the inscribed circle, so the same
        // off-centre offset is outside near the top and inside near the base.
        assertFalse(contains(TouchButtonShape.POLYGON, 140f, 110f, TouchButtonShape.POLY_TRIANGLE))
        assertTrue(contains(TouchButtonShape.POLYGON, 140f, 170f, TouchButtonShape.POLY_TRIANGLE))
    }

    @Test
    fun aSquareDrawnFromAWideBoxIsHitTestedAsTheCentredSquareItIsDrawnAs() {
        // The editor and the overlay both draw a fixed-aspect shape through shapeRect(), then hit
        // test the same rectangle. A square taken from a 100x200 box is 100x100 and centred, so the
        // box's own left edge is outside it while its centre is inside.
        val drawn = RectF()
        TouchButtonShape.shapeRect(drawn, 100f, 100f, 200f, 300f, TouchButtonShape.SQUARE)
        assertEquals(100f, drawn.width(), 0.0001f)
        assertEquals(100f, drawn.height(), 0.0001f)
        assertEquals(150f, drawn.centerX(), 0.0001f)
        assertEquals(200f, drawn.centerY(), 0.0001f)
        assertTrue(TouchButtonShape.contains(TouchButtonShape.SQUARE, 0, 0f, drawn, 150f, 200f))
        assertFalse(TouchButtonShape.contains(TouchButtonShape.SQUARE, 0, 0f, drawn, 105f, 105f))
    }

    @Test
    fun aFixedAspectShapeUsesOneSide() {
        assertTrue(TouchButtonShape.isFixedAspect(TouchButtonShape.CIRCLE))
        assertTrue(TouchButtonShape.isFixedAspect(TouchButtonShape.SQUARE))
        assertFalse(TouchButtonShape.isFixedAspect(TouchButtonShape.RECTANGLE))
        assertFalse(TouchButtonShape.isFixedAspect(TouchButtonShape.POLYGON))
    }

    @Test
    fun everyShapeAndPolygonInTheCatalogIsValid() {
        for (shape in 0 until TouchButtonShape.SHAPE_COUNT) {
            assertTrue("shape $shape", TouchButtonShape.isValidShape(shape))
        }
        for (polygon in 0 until TouchButtonShape.POLY_COUNT) {
            assertTrue("polygon $polygon", TouchButtonShape.isValidPolygon(polygon))
        }
        assertFalse(TouchButtonShape.isValidShape(TouchButtonShape.SHAPE_COUNT))
        assertFalse(TouchButtonShape.isValidPolygon(TouchButtonShape.POLY_COUNT))
    }

    @Test
    fun aSquareButtonIsDrawnAsTheSmallerSide() {
        val spec = TouchControlConfig.ButtonSpec(
            "A", 29, 0, 0.5f, 0.5f, 80f, 40f, TouchButtonShape.SQUARE,
            0, 0, 0,
        )
        assertEquals(40f, spec.widthDp, 0.0001f)
        assertEquals(40f, spec.heightDp, 0.0001f)
    }
}

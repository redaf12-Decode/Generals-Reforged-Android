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

import android.content.Context
import android.graphics.Matrix
import android.graphics.SurfaceTexture
import android.media.MediaPlayer
import android.net.Uri
import android.view.Surface
import android.view.TextureView
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalInspectionMode
import androidx.compose.ui.viewinterop.AndroidView
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import com.ports.zerohourreforged.R

/**
 * The battle footage the reference launcher plays behind its menu, ported.
 *
 * <p>Three layers, in the reference's order: the game's battle footage, muted and looped and
 * cropped to fill the screen; a dark wash that keeps the launcher's text at its contrast; and the
 * reference's ruler grid and corner frame drawn over it. The content is composed above all three,
 * so nothing here can move a control.
 *
 * <p>The wash is what makes the port safe rather than a copy: the footage is bright in places, and
 * `WcagContrastTest` pins the palette against the ground. With the wash at [SCRIM_TOP] to
 * [SCRIM_BOTTOM] and the content's own ground at [CONTENT_ALPHA], even a white frame composites to
 * a surface dark enough for every text pair the theme ships. In the light mode the wash is white
 * instead, and the same composite argument holds against a pure black frame.
 *
 * @param dark which wash to draw: black under the dark scheme, white under the light one. The frame
 *   and the grid are the reference's blue in both, which reads on either ground.
 */
@Composable
internal fun BattleBackdrop(dark: Boolean, modifier: Modifier = Modifier) {
    val wash = if (dark) Color.Black else Color.White
    val washTop = if (dark) SCRIM_TOP else LIGHT_SCRIM_TOP
    val washBottom = if (dark) SCRIM_BOTTOM else LIGHT_SCRIM_BOTTOM
    Box(
        modifier = modifier
            .fillMaxSize()
            .background(Color(if (dark) BrandPalette.BattleGround else BrandPalette.BattleLightGround)),
    ) {
        // A preview has no media stack and no surface; it draws the ground, the wash and the grid.
        if (!LocalInspectionMode.current) {
            BattleFootage(modifier = Modifier.fillMaxSize())
        }
        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(
                    Brush.verticalGradient(
                        listOf(
                            wash.copy(alpha = washTop),
                            wash.copy(alpha = washBottom),
                        ),
                    ),
                ),
        )
        BattleGrid(modifier = Modifier.fillMaxSize())
    }
}

/**
 * The wash over the footage at the top of the screen; the content sits on this in the header.
 *
 * <p>This is the reference's arrangement with the numbers this palette needs: the reference dims
 * the frame and lets the menu be a thin sheet over it, which is why its footage reads as footage
 * rather than as a wallpaper behind a solid page.
 */
internal const val SCRIM_TOP = 0.70f

/** The wash at the bottom, where the bottom bar sits. */
internal const val SCRIM_BOTTOM = 0.80f

/**
 * The same two stops in the light mode, where the wash is white.
 *
 * <p>Stronger than the dark pair because a light ground over a photograph is the harder case: the
 * pale surface has to stay pale enough for its dark text, so the wash does more of the work.
 */
internal const val LIGHT_SCRIM_TOP = 0.78f
internal const val LIGHT_SCRIM_BOTTOM = 0.85f

/**
 * The alpha of the content's own ground over the washed footage.
 *
 * <p>Nearly nothing, on purpose: the footage is what the finish is for, and the wash above already
 * carries the contrast.  Not zero: a trace of the ground keeps a bright frame from changing the
 * page's colour from one frame to the next, and keeps the composite the contrast proof describes
 * exactly what is drawn.  A pure white frame under [SCRIM_TOP] still clears 4.5:1 for every text
 * pair the palette pins.
 */
internal const val CONTENT_ALPHA = 0.22f

/** The reference's ruler grid, in its units: one u is the screen height / 460.8. */
private const val UNITS = 460.8f

/** The grid's step and the frame's inset, in the reference's units. */
private const val GRID_STEP = 10f
private const val FRAME_INSET = 10f

/** The lit corner bar's length and its distance from the frame's corner, in the reference's units. */
private const val CORNER_LENGTH = 85f
private const val CORNER_OFFSET = 20f

/**
 * The near-black ground's faint ruler grid and its double blue frame, every fifth line stronger,
 * with the lit cyan stroke the reference puts at the top-left and bottom-right of the frame.
 *
 * <p>Drawn in the reference's own units rather than in dp: the lines are a texture at any size, and
 * tying them to the screen's height is what keeps the density the same on a phone and a tablet.
 */
@Composable
private fun BattleGrid(modifier: Modifier = Modifier) {
    Canvas(modifier = modifier) {
        val u = size.height / UNITS
        val step = GRID_STEP * u
        var index = 0
        var x = 0f
        while (x < size.width) {
            drawRect(
                color = Color(if (index % 5 == 0) BrandPalette.BattleGridLineStrong else BrandPalette.BattleGridLine),
                topLeft = Offset(x, 0f),
                size = Size(maxOf(1f, u), size.height),
            )
            x += step
            index++
        }
        index = 0
        var y = 0f
        while (y < size.height) {
            drawRect(
                color = Color(if (index % 5 == 0) BrandPalette.BattleGridLineStrong else BrandPalette.BattleGridLine),
                topLeft = Offset(0f, y),
                size = Size(size.width, maxOf(1f, u)),
            )
            y += step
            index++
        }

        val inset = FRAME_INSET * u
        val line = maxOf(2f, u)
        drawRect(
            color = Color(BrandPalette.BattleFrame),
            topLeft = Offset(inset, inset),
            size = Size(size.width - 2 * inset, size.height - 2 * inset),
            style = Stroke(width = line),
        )
        drawRect(
            color = Color(BrandPalette.BattleFrame).copy(alpha = 0.5f),
            topLeft = Offset(inset + 4 * u, inset + 4 * u),
            size = Size(size.width - 2 * inset - 8 * u, size.height - 2 * inset - 8 * u),
            style = Stroke(width = line),
        )
        val lit = Color(BrandPalette.BattleEdgeLit)
        val bar = maxOf(2f, u)
        drawRect(
            color = lit,
            topLeft = Offset(inset + CORNER_OFFSET * u, inset - bar / 2),
            size = Size(CORNER_LENGTH * u, bar),
        )
        drawRect(
            color = lit,
            topLeft = Offset(
                size.width - inset - CORNER_OFFSET * u - CORNER_LENGTH * u,
                size.height - inset - bar / 2,
            ),
            size = Size(CORNER_LENGTH * u, bar),
        )
    }
}

/**
 * The footage itself: a [TextureView] fed by one muted, looping [MediaPlayer], cropped to fill.
 *
 * <p>Ported from the reference launcher's `Battle` view, minus its blurred copy: that copy exists
 * for the reference's one frosted panel, and this launcher's cards are already translucent panes.
 *
 * <p>Every failure is silent by design - the footage is decoration, and a device without the codec
 * or a test host without a media stack still gets the ground, the grid and the frame. The player is
 * released with the surface and paused with the Activity, so it never decodes behind the game or
 * while the launcher is in the background.
 */
@Composable
private fun BattleFootage(modifier: Modifier = Modifier) {
    val context = LocalContext.current
    val lifecycleOwner = LocalLifecycleOwner.current
    val view = remember(context) { BattleTextureView(context) }

    DisposableEffect(lifecycleOwner, view) {
        val observer = LifecycleEventObserver { _, event ->
            when (event) {
                Lifecycle.Event.ON_RESUME -> view.resume()
                Lifecycle.Event.ON_PAUSE -> view.pause()
                else -> Unit
            }
        }
        lifecycleOwner.lifecycle.addObserver(observer)
        onDispose {
            lifecycleOwner.lifecycle.removeObserver(observer)
            view.releasePlayer()
        }
    }

    AndroidView(factory = { view }, modifier = modifier)
}

/**
 * The [TextureView] half of [BattleFootage]: one decoder, created when the surface arrives and
 * released when it goes away, exactly as the reference's view does it.
 */
private class BattleTextureView(context: Context) :
    TextureView(context),
    TextureView.SurfaceTextureListener {

    private var player: MediaPlayer? = null
    private var surface: Surface? = null

    init {
        surfaceTextureListener = this
    }

    override fun onSurfaceTextureAvailable(texture: SurfaceTexture, width: Int, height: Int) {
        surface = Surface(texture)
        val created = MediaPlayer()
        try {
            created.setDataSource(
                context,
                Uri.parse("android.resource://${context.packageName}/${R.raw.battle}"),
            )
            created.setSurface(surface)
            created.isLooping = true
            created.setVolume(0f, 0f)
            created.setOnPreparedListener { started -> if (started === player) started.start() }
            created.setOnVideoSizeChangedListener { _, videoWidth, videoHeight ->
                cover(videoWidth, videoHeight)
            }
            created.setOnErrorListener { _, _, _ ->
                releasePlayer()
                true
            }
            player = created
            created.prepareAsync()
        } catch (failure: Exception) {
            created.release()
            surface?.release()
            surface = null
            player = null
        }
    }

    override fun onSurfaceTextureSizeChanged(texture: SurfaceTexture, width: Int, height: Int) {
        player?.let { cover(it.videoWidth, it.videoHeight) }
    }

    override fun onSurfaceTextureDestroyed(texture: SurfaceTexture): Boolean {
        releasePlayer()
        return true
    }

    override fun onSurfaceTextureUpdated(texture: SurfaceTexture) = Unit

    fun pause() {
        val playing = player ?: return
        try {
            if (playing.isPlaying) playing.pause()
        } catch (failure: IllegalStateException) {
            // A player released under us: the surface is going away and nothing needs pausing.
        }
    }

    fun resume() {
        val playing = player ?: return
        try {
            if (!playing.isPlaying) playing.start()
        } catch (failure: IllegalStateException) {
            // Not prepared yet, or already released: the prepared listener starts it when it can.
        }
    }

    fun releasePlayer() {
        player?.let { playing ->
            try {
                playing.release()
            } catch (failure: IllegalStateException) {
                // Already released.
            }
        }
        player = null
        surface?.release()
        surface = null
    }

    /** object-fit: cover - the frame scaled to fill the view, the overflow cut evenly. */
    private fun cover(videoWidth: Int, videoHeight: Int) {
        if (videoWidth <= 0 || videoHeight <= 0 || width <= 0 || height <= 0) return
        val scale = maxOf(width.toFloat() / videoWidth, height.toFloat() / videoHeight)
        val matrix = Matrix()
        matrix.setScale(
            videoWidth * scale / width,
            videoHeight * scale / height,
            width / 2f,
            height / 2f,
        )
        setTransform(matrix)
    }
}

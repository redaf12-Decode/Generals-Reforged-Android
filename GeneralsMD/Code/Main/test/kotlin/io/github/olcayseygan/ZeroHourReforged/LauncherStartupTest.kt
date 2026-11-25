// Copyright 2026 İlyas Akın
// GPL-3.0-or-later
package io.github.olcayseygan.ZeroHourReforged

import android.os.Bundle
import android.os.Looper
import android.view.View
import android.view.ViewGroup
import androidx.lifecycle.Lifecycle
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config

/**
 * The launcher's startup path, executed rather than inspected.
 *
 * <p>It exists because the launcher once died on its first frame and nothing in the build noticed:
 * `ApplicationHeader` loaded the application icon with `painterResource(R.mipmap.ic_launcher)`, which
 * on every supported device resolves to the adaptive icon (`mipmap-anydpi-v26/ic_launcher.xml`).
 * Compose can decode vectors and bitmaps but not an `<adaptive-icon>`, so it threw
 * `IllegalArgumentException: Only VectorDrawables and rasterized asset types are supported` while the
 * launcher composed, the process died, and the player saw the splash screen and then the home screen.
 * The APK, the theme contract, the manifest and all the static checks were green.
 *
 * <p>So this builds the real Activity against the real manifest, resources and Compose tree, and
 * fails if the startup path throws. Robolectric runs the Android framework's own code on the host,
 * which is what makes the failure reproducible in CI without a device - it executes composition and
 * layout, so anything thrown while the screen is built surfaces here.
 *
 * <p>The lifecycle cases are here for the same reason: a launcher that opens but dies on the way back
 * from the background is equally broken, and equally invisible to a compile.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = NativeApplication::class)
class LauncherStartupTest {

    /** Runs everything the main looper has queued: composition, effects, layout. */
    private fun settle() = repeat(5) { shadowOf(Looper.getMainLooper()).idle() }

    /** The Compose host view, found by name so no internal Compose class is imported. */
    private fun composeViewIn(root: View): View? {
        if (root.javaClass.name.contains("AndroidComposeView")) return root
        if (root !is ViewGroup) return null
        for (i in 0 until root.childCount) {
            composeViewIn(root.getChildAt(i))?.let { return it }
        }
        return null
    }

    @Test
    fun theApplicationInstallsItsCrashLogger() {
        // Robolectric has already created and started the configured Application.  Installing the
        // handler is part of that start, so assert the running instance rather than constructing an
        // unattached Application and calling onCreate a second time.
        val application = RuntimeEnvironment.getApplication()
        assertTrue(application is NativeApplication)
        assertNotNull(
            "NativeApplication must install an uncaught-exception handler",
            Thread.getDefaultUncaughtExceptionHandler(),
        )
    }

    @Test
    fun theLauncherComesUpAndComposesItsScreen() {
        val activity = Robolectric.buildActivity(SetupActivity::class.java).setup().get()
        settle()

        assertFalse("the launcher finished during startup", activity.isFinishing)
        assertFalse("the launcher was destroyed during startup", activity.isDestroyed)
        assertEquals(Lifecycle.State.RESUMED, activity.lifecycle.currentState)
        assertNotNull(
            "no Compose content was installed: setContent never produced a composition",
            composeViewIn(activity.window.decorView),
        )
    }

    @Test
    fun theCompatibilityScreenComesUpAndComposesItsScreen() {
        val activity = Robolectric.buildActivity(CompatibilityActivity::class.java).setup().get()
        settle()

        assertFalse(activity.isFinishing)
        assertNotNull(composeViewIn(activity.window.decorView))
    }

    @Test
    fun theLauncherSurvivesGoingToTheBackgroundAndBack() {
        val controller = Robolectric.buildActivity(SetupActivity::class.java).setup()
        settle()

        controller.pause().stop()
        settle()
        assertFalse("the launcher finished when it was stopped", controller.get().isFinishing)

        controller.start().resume().visible()
        settle()
        val activity = controller.get()
        assertFalse("the launcher finished when it came back", activity.isFinishing)
        assertEquals(Lifecycle.State.RESUMED, activity.lifecycle.currentState)
        assertNotNull(composeViewIn(activity.window.decorView))
    }

    @Test
    fun theLauncherIsRecreatedAfterProcessDeath() {
        val first = Robolectric.buildActivity(SetupActivity::class.java).setup()
        settle()
        val state = Bundle()
        first.saveInstanceState(state).pause().stop().destroy()
        settle()

        // What the system does after killing the process: a new Activity that receives the saved
        // bundle. The launcher re-reads its state from disk, so nothing here may throw.
        val second = Robolectric.buildActivity(SetupActivity::class.java)
            .create(state).start().resume().visible()
        settle()
        val activity = second.get()
        assertFalse("the recreated launcher finished", activity.isFinishing)
        assertEquals(Lifecycle.State.RESUMED, activity.lifecycle.currentState)
        assertNotNull(composeViewIn(activity.window.decorView))
    }

    @Test
    fun theLauncherIsNotRecreatedTwiceByTheSameLaunch() {
        // One launch, one Activity: a second instance would mean the launcher started itself again,
        // and with it a second Compose tree over the same state.
        val controller = Robolectric.buildActivity(SetupActivity::class.java).setup()
        settle()
        assertFalse(controller.get().isFinishing)
        assertTrue(shadowOf(controller.get()).nextStartedActivity == null)
    }
}

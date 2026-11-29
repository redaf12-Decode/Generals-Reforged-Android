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

package com.ports.zerohourreforged;

import android.opengl.EGL14;
import android.opengl.EGLConfig;
import android.opengl.EGLContext;
import android.opengl.EGLDisplay;
import android.opengl.EGLSurface;
import android.opengl.GLES20;
import android.util.Log;

/**
 * Asks the OpenGL ES driver what GPU it is driving, through a one-pixel off-screen EGL surface.
 *
 * <p>This is the only way a launcher can learn the GPU's name: Android exposes no property for it,
 * and {@code Build.MODEL} names the phone, not the graphics processor.  The technique is the one the
 * Android port has always used - create a context, read {@code GL_RENDERER}, tear everything down -
 * with the parts that matter made explicit here:
 *
 * <ul>
 *   <li>a PBUFFER configuration and a 1x1 surface, so no window is created and nothing on screen
 *       changes;</li>
 *   <li>every handle released in reverse order, after unbinding the context with
 *       {@code eglMakeCurrent(display, NO_SURFACE, NO_SURFACE, NO_CONTEXT)} - destroying a current
 *       context is undefined behaviour in EGL;</li>
 *   <li>every failure path returns {@link GlesRenderer#UNAVAILABLE} instead of throwing, because a
 *       launcher must still open on a device whose driver refuses to answer;</li>
 *   <li>the answer cached for the life of the process: a context costs a driver initialisation, and
 *       the GPU does not change between screens.</li>
 * </ul>
 *
 * <p>It is not the game's context.  SDL3 is never initialised here, no swapchain is created, and the
 * probe runs on a background thread - see {@link GpuDetection}.
 */
final class EglGpuProbe {

    private static final String TAG = "ZH.GpuProbe";

    /** The cached answer; null until the first probe, which may legitimately fail. */
    private GlesRenderer cached;

    /** The probe, once.  Synchronised so two callers never drive EGL at the same time. */
    synchronized GlesRenderer read() {
        if (cached != null) {
            return cached;
        }
        cached = readUncached();
        return cached;
    }

    /** Forgets the cached answer, so the next {@link #read()} asks the driver again. */
    synchronized void clear() {
        cached = null;
    }

    private static GlesRenderer readUncached() {
        EGLDisplay display = EGL14.EGL_NO_DISPLAY;
        EGLContext context = EGL14.EGL_NO_CONTEXT;
        EGLSurface surface = EGL14.EGL_NO_SURFACE;
        try {
            display = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY);
            if (display == null || display == EGL14.EGL_NO_DISPLAY) {
                Log.w(TAG, "no EGL display");
                return GlesRenderer.UNAVAILABLE;
            }
            int[] version = new int[2];
            if (!EGL14.eglInitialize(display, version, 0, version, 1)) {
                Log.w(TAG, "eglInitialize failed: 0x" + Integer.toHexString(EGL14.eglGetError()));
                return GlesRenderer.UNAVAILABLE;
            }

            // ES2 is the floor for a context that can read GL_RENDERER; every device this app runs on
            // (minSdk 34) has it.  A PBUFFER surface needs no window and no display.
            int[] configAttributes = {
                EGL14.EGL_RENDERABLE_TYPE, EGL14.EGL_OPENGL_ES2_BIT,
                EGL14.EGL_SURFACE_TYPE, EGL14.EGL_PBUFFER_BIT,
                EGL14.EGL_NONE,
            };
            EGLConfig[] configs = new EGLConfig[1];
            int[] configCount = new int[1];
            if (!EGL14.eglChooseConfig(display, configAttributes, 0, configs, 0, 1, configCount, 0)
                    || configCount[0] < 1) {
                Log.w(TAG, "no PBUFFER ES2 configuration: 0x"
                        + Integer.toHexString(EGL14.eglGetError()));
                return GlesRenderer.UNAVAILABLE;
            }

            int[] contextAttributes = {
                EGL14.EGL_CONTEXT_CLIENT_VERSION, 2,
                EGL14.EGL_NONE,
            };
            context = EGL14.eglCreateContext(display, configs[0], EGL14.EGL_NO_CONTEXT,
                    contextAttributes, 0);
            if (context == null || context == EGL14.EGL_NO_CONTEXT) {
                Log.w(TAG, "eglCreateContext failed: 0x"
                        + Integer.toHexString(EGL14.eglGetError()));
                return GlesRenderer.UNAVAILABLE;
            }

            int[] surfaceAttributes = {
                EGL14.EGL_WIDTH, 1,
                EGL14.EGL_HEIGHT, 1,
                EGL14.EGL_NONE,
            };
            surface = EGL14.eglCreatePbufferSurface(display, configs[0], surfaceAttributes, 0);
            if (surface == null || surface == EGL14.EGL_NO_SURFACE) {
                Log.w(TAG, "eglCreatePbufferSurface failed: 0x"
                        + Integer.toHexString(EGL14.eglGetError()));
                return GlesRenderer.UNAVAILABLE;
            }
            if (!EGL14.eglMakeCurrent(display, surface, surface, context)) {
                Log.w(TAG, "eglMakeCurrent failed: 0x" + Integer.toHexString(EGL14.eglGetError()));
                return GlesRenderer.UNAVAILABLE;
            }

            String renderer = GLES20.glGetString(GLES20.GL_RENDERER);
            String vendor = GLES20.glGetString(GLES20.GL_VENDOR);
            String glVersion = GLES20.glGetString(GLES20.GL_VERSION);
            if (renderer == null || renderer.trim().isEmpty()) {
                Log.w(TAG, "the driver reported no GL_RENDERER");
                return GlesRenderer.UNAVAILABLE;
            }
            GlesRenderer result = new GlesRenderer(renderer, vendor, glVersion,
                    GlesRenderer.parseGlesVersion(glVersion));
            Log.i(TAG, "GL_RENDERER=" + renderer + " GL_VERSION=" + glVersion);
            return result;
        } catch (Throwable t) {
            // A driver that throws from its own query must not take the launcher with it.
            Log.w(TAG, "GPU identification failed", t);
            return GlesRenderer.UNAVAILABLE;
        } finally {
            release(display, context, surface);
        }
    }

    private static void release(EGLDisplay display, EGLContext context, EGLSurface surface) {
        if (display == null || display == EGL14.EGL_NO_DISPLAY) {
            return;
        }
        try {
            EGL14.eglMakeCurrent(display, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_SURFACE,
                    EGL14.EGL_NO_CONTEXT);
            if (surface != null && surface != EGL14.EGL_NO_SURFACE) {
                EGL14.eglDestroySurface(display, surface);
            }
            if (context != null && context != EGL14.EGL_NO_CONTEXT) {
                EGL14.eglDestroyContext(display, context);
            }
            EGL14.eglTerminate(display);
        } catch (Throwable t) {
            Log.w(TAG, "releasing the probe's EGL objects failed", t);
        }
    }
}

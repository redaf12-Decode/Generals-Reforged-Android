/*
 * AudioFocusController for Zero Hour Reforged
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.util.Log;

import java.lang.ref.WeakReference;

/**
 * Audio interruption and recovery, through the platform's audio focus.
 *
 * <p>Android expects the app that is playing to ask for audio focus and to give the sound up when
 * another app takes it: a phone call, a voice assistant, a video in another window. SDL3's
 * {@code SDLActivity} does not ask for focus (its audio manager only tracks devices), so without
 * this the game keeps its stream open and mixes with the interruption.
 *
 * <p>The controller owns the focus request, the listener and the becoming-noisy receiver (headphones
 * unplugged), and reports these cases to its {@link Listener}:
 *
 * <ul>
 *   <li>a transient loss (a call): pause the game, and resume it when focus comes back;
 *   <li>a permanent loss (another app took over for good): pause the game, and ask again the next
 *       time the player brings the game to the front;
 *   <li>a duck request (a notification, a navigation prompt): keep playing; the platform lowers the
 *       game's volume for the length of the sound;
 *   <li>gain: resume.
 * </ul>
 *
 * <p>The listener is held weakly and the receiver is registered against the application context, so
 * a controller that outlives its Activity cannot keep the Activity alive.
 */
final class AudioFocusController implements AudioManager.OnAudioFocusChangeListener {

    private static final String TAG = "GeneralsAndroid";

    /** What the owner does when the sound must stop, and when it may start again. */
    interface Listener {
        /** Pause the game. {@code permanentLoss} means focus must be asked for again later. */
        void onAudioInterrupted(boolean permanentLoss);

        /** Resume the game; focus is held again. */
        void onAudioResumed();
    }

    private final Context appContext;
    private final AudioManager audioManager;
    private final AudioFocusRequest request;
    private final WeakReference<Listener> listener;

    private final BroadcastReceiver becomingNoisy = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            if (AudioManager.ACTION_AUDIO_BECOMING_NOISY.equals(intent.getAction())) {
                // The output is about to change under us (headphones unplugged): the platform's
                // documented response is to pause, not to keep playing out of the speaker.
                Log.i(TAG, "audio becoming noisy: pausing");
                interrupted = true;
                notifyInterrupted(true);
            }
        }
    };

    private boolean focused;
    private boolean interrupted;
    private boolean noisyRegistered;
    private boolean released;

    AudioFocusController(Context context, Listener listener) {
        this.appContext = context.getApplicationContext();
        this.audioManager = (AudioManager) appContext.getSystemService(Context.AUDIO_SERVICE);
        this.listener = new WeakReference<>(listener);
        AudioAttributes attributes = new AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_GAME)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                .build();
        this.request = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                .setAudioAttributes(attributes)
                // A duck request is a notification or a navigation prompt, not a call: the platform
                // lowers our volume and the game keeps running.  Asking to pause on duck turned every
                // notification into a native-thread pause, and some apps never gave focus back.
                .setWillPauseWhenDucked(false)
                .setOnAudioFocusChangeListener(this)
                .build();
    }

    /**
     * Asks for audio focus, once, and answers whether the game may play: focus is held <em>and</em>
     * no interruption is in progress. A transient loss keeps the request, so the platform's later
     * gain is the only thing that can clear it.
     */
    boolean request() {
        if (released || audioManager == null) {
            return false;
        }
        if (!focused) {
            int result;
            try {
                result = audioManager.requestAudioFocus(request);
            } catch (RuntimeException e) {
                Log.e(TAG, "could not request audio focus", e);
                return false;
            }
            focused = result == AudioManager.AUDIOFOCUS_REQUEST_GRANTED;
            if (focused) {
                registerNoisy();
            } else {
                Log.w(TAG, "audio focus was refused: " + result);
            }
        }
        return focused && !interrupted;
    }

    /**
     * Whether an interruption is in progress (a transient loss whose gain has not arrived, or a
     * permanent loss that has to be re-requested). A refused request is not an interruption: a game
     * must still start on a device that will not give it the sound.
     */
    boolean isInterrupted() {
        return interrupted;
    }

    /** Gives focus back. Called when the game stops being interactive. */
    void abandon() {
        unregisterNoisy();
        // The request is dropped, so whatever interruption was being tracked is over as far as this
        // controller is concerned; the next request establishes the state afresh.
        interrupted = false;
        if (!focused || audioManager == null) {
            focused = false;
            return;
        }
        focused = false;
        try {
            audioManager.abandonAudioFocusRequest(request);
        } catch (RuntimeException e) {
            Log.w(TAG, "could not abandon audio focus", e);
        }
    }

    /** The controller's owner is going away: nothing may call back into it afterwards. */
    void release() {
        released = true;
        abandon();
        listener.clear();
    }

    @Override
    public void onAudioFocusChange(int focusChange) {
        switch (focusChange) {
            case AudioManager.AUDIOFOCUS_GAIN:
                focused = true;
                // Only a loss that actually paused the game needs a resume.  A gain after a duck
                // request we ignored must not call back into the activity.
                boolean wasInterrupted = interrupted;
                interrupted = false;
                registerNoisy();
                if (wasInterrupted) {
                    notifyResumed();
                }
                break;
            case AudioManager.AUDIOFOCUS_LOSS:
                // Permanent: the request is gone, so it has to be made again before resuming.
                focused = false;
                interrupted = true;
                unregisterNoisy();
                notifyInterrupted(true);
                break;
            case AudioManager.AUDIOFOCUS_LOSS_TRANSIENT:
                // A call or another full interruption.  The request stays alive, so the platform's
                // later gain is what resumes the game.
                interrupted = true;
                notifyInterrupted(false);
                break;
            case AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK:
                // A notification or a navigation prompt asked for less volume, not for a stop.
                // Pausing here froze the match until that app gave focus back, which some never do;
                // the platform ducks our stream instead and the game keeps playing.
                Log.i(TAG, "audio focus duck request: the game keeps playing");
                break;
            default:
                break;
        }
    }

    private void notifyInterrupted(boolean permanentLoss) {
        Listener target = listener.get();
        if (target != null) {
            target.onAudioInterrupted(permanentLoss);
        }
    }

    private void notifyResumed() {
        Listener target = listener.get();
        if (target != null) {
            target.onAudioResumed();
        }
    }

    private void registerNoisy() {
        if (noisyRegistered || released) {
            return;
        }
        try {
            appContext.registerReceiver(becomingNoisy,
                    new IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY),
                    Context.RECEIVER_NOT_EXPORTED);
            noisyRegistered = true;
        } catch (RuntimeException e) {
            Log.w(TAG, "could not watch for the output becoming noisy", e);
        }
    }

    private void unregisterNoisy() {
        if (!noisyRegistered) {
            return;
        }
        noisyRegistered = false;
        try {
            appContext.unregisterReceiver(becomingNoisy);
        } catch (RuntimeException e) {
            Log.w(TAG, "could not stop watching for the output becoming noisy", e);
        }
    }
}

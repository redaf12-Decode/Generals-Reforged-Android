/*
 * SetupActivity for Zero Hour Reforged
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 *
 * The launcher/setup screen of the Android port's application shell (Generals-Reforged,
 * android/app/src/main/java/io/github/olcayseygan/zerohourreforged/SetupActivity.java), adapted to
 * this port's folder model: the engine is rooted at the player's own folder (a real path, read with
 * "all files access") instead of at a staged copy, so there is no copy to run and no progress bar
 * to drive, and the screen is built from platform views rather than Compose.
 */
package io.github.olcayseygan.ZeroHourReforged;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;

/**
 * The launcher: choose the folder Zero Hour is installed in, check it, start the game.
 *
 * <p>This is the one screen that exists outside the game, and it exists because the engine's file
 * access is POSIX: it needs a real directory it can {@code chdir} into and enumerate. The system
 * folder picker ({@code ACTION_OPEN_DOCUMENT_TREE}) answers with a {@code content://} tree URI,
 * which {@link FolderPicker} maps onto the directory the volume is mounted at; reading that path is
 * what "all files access" is for, so the screen asks for it before it can offer the picker.
 *
 * <p>The game Activity is started only when the folder validates - Zero Hour's {@code INIZH.big} and
 * the base game's {@code Textures.big} where the engine looks - and it is handed the folder it is to
 * be rooted at. The reason a folder did not validate is shown here, in words, rather than letting
 * the engine fail with a missing-archive message.
 *
 * <p>Lifecycle: the screen keeps no static state, survives a rotation without recreating (the
 * manifest declares the configuration changes), restores what it was showing after a process
 * death, and drops every callback into a destroyed instance (the staging-free equivalent of the
 * port's {@code destroyed} flag). The game runs on top of it, so Back from the game returns here.
 */
public class SetupActivity extends Activity {

    private static final String TAG = "ZeroHourReforged";

    /** A problem the game activity found, passed back so the player sees the exact reason. */
    public static final String EXTRA_PROBLEM = "io.github.olcayseygan.ZeroHourReforged.setup_problem";

    private static final int REQUEST_PICK_FOLDER = 0x5a01;

    private static final String KEY_STATE = "state";
    private static final String KEY_PROBLEM = "problem";

    // The palette is stated here rather than taken from the theme: the screen is drawn with
    // platform views and must not depend on a generated resource to look right.
    private static final int COLOR_BACKGROUND = 0xFF0B0F0B;
    private static final int COLOR_CARD = 0xFF161C16;
    private static final int COLOR_TEXT = 0xFFF2F2EC;
    private static final int COLOR_MUTED = 0xFF9AA79A;
    private static final int COLOR_ACCENT = 0xFFD8A62A;

    /** What the screen is telling the player; every value is one of the launcher's real situations. */
    private enum State {
        NEED_PERMISSION,
        NO_FOLDER,
        INVALID,
        NO_BASE_GAME,
        READY,
        LAUNCHING
    }

    private State state = State.NO_FOLDER;
    private String detail = "";
    private String problem;

    private TextView statusView;
    private TextView detailView;
    private TextView pathView;
    private ProgressBar progress;
    private Button chooseButton;
    private Button launchButton;
    private Button permissionButton;
    private Button forgetButton;

    private AlertDialog problemDialog;

    private boolean resumed;
    private boolean destroyed;

    /** A start is in flight: the launcher is showing "starting" until it comes back to the front. */
    private boolean launchInFlight;

    // --- Lifecycle ------------------------------------------------------------------------

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        Log.i(TAG, "SetupActivity.onCreate");
        buildUi();
        if (savedInstanceState != null) {
            String savedState = savedInstanceState.getString(KEY_STATE);
            if (savedState != null) {
                try {
                    state = State.valueOf(savedState);
                } catch (IllegalArgumentException ignored) {
                    // an unknown value from an older build: refresh() recomputes it anyway
                }
            }
            problem = savedInstanceState.getString(KEY_PROBLEM);
        }
        handleIntent(getIntent());
        refresh();
        consumeProblem();
    }

    @Override
    protected void onStart() {
        super.onStart();
        Log.i(TAG, "SetupActivity.onStart");
    }

    @Override
    protected void onRestart() {
        super.onRestart();
        // Nothing to rebuild: onStart and onResume follow, and onResume re-reads the folder. Kept
        // explicit so the transition is logged and a future cache has one place to live.
        Log.i(TAG, "SetupActivity.onRestart");
    }

    @Override
    protected void onResume() {
        super.onResume();
        resumed = true;
        // The launcher is in front again: whatever start was in flight is over, and the folder may
        // have been granted or revoked while the settings screen was open.
        launchInFlight = false;
        GameLaunchGate.launcherResumed();
        refresh();
        Log.i(TAG, "SetupActivity.onResume");
    }

    @Override
    protected void onPause() {
        resumed = false;
        super.onPause();
        Log.i(TAG, "SetupActivity.onPause");
    }

    @Override
    protected void onStop() {
        super.onStop();
        // The launcher is no longer visible: the game is on top, or the player went elsewhere.
        // Nothing is torn down here - the folder, the views and the dialog all survive a stop, and
        // onResume re-reads the folder and releases the launch gate.
        Log.i(TAG, "SetupActivity.onStop");
    }

    @Override
    protected void onDestroy() {
        destroyed = true;
        dismissProblem();
        super.onDestroy();
        Log.i(TAG, "SetupActivity.onDestroy");
    }

    @Override
    protected void onSaveInstanceState(Bundle outState) {
        super.onSaveInstanceState(outState);
        outState.putString(KEY_STATE, state.name());
        if (problem != null) {
            outState.putString(KEY_PROBLEM, problem);
        }
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        // The game sent the player back with a reason, or the task was restored on this activity.
        handleIntent(intent);
        refresh();
        consumeProblem();
    }

    /** Shows, once, the problem a caller left for this screen. */
    private void consumeProblem() {
        if (problem != null) {
            String pending = problem;
            problem = null;
            showProblem(pending);
        }
    }

    /** Reads the extras a caller (the game activity) left for this screen. */
    private void handleIntent(Intent intent) {
        if (intent == null) {
            return;
        }
        String extra = intent.getStringExtra(EXTRA_PROBLEM);
        if (extra != null && !extra.isEmpty()) {
            problem = extra;
            intent.removeExtra(EXTRA_PROBLEM);
        }
    }

    // --- The folder picker ----------------------------------------------------------------

    private void pickFolder() {
        if (!hasFileAccess()) {
            // The picker would hand back a tree URI that cannot be read by path without it.
            requestFileAccess();
            return;
        }
        try {
            startActivityForResult(FolderPicker.createIntent("Choose the Command & Conquer Generals "
                    + "Zero Hour folder"), REQUEST_PICK_FOLDER);
        } catch (ActivityNotFoundException e) {
            Log.e(TAG, "no folder picker on this device", e);
            showProblem("This device has no folder picker, so the game folder cannot be chosen.");
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        boolean hasUri = data != null && data.getData() != null;
        SafPickerResult.Outcome outcome = SafPickerResult.classify(
                REQUEST_PICK_FOLDER, requestCode, resultCode, hasUri);
        Log.i(TAG, "picker returned: resultCode=" + resultCode + " outcome=" + outcome);
        if (outcome == SafPickerResult.Outcome.IGNORE) {
            return;
        }
        if (outcome == SafPickerResult.Outcome.CANCELLED) {
            // Cancelled or a malformed result: keep whatever was already there.
            refresh();
            return;
        }

        Uri tree = data.getData();
        String name;
        String path;
        try {
            // The picked URI is a tree, not a document, and the provider may refuse it outright:
            // nothing here may throw out of the callback, or the app dies on the UI thread.
            name = FolderPicker.displayName(getContentResolver(), tree);
            path = FolderPicker.realPath(tree);
        } catch (RuntimeException e) {
            Log.e(TAG, "could not read the picked folder", e);
            showProblem("The picked folder could not be read. Choose it again, or move the game "
                    + "to internal storage (for example /sdcard/Games/ZeroHour).");
            refresh();
            return;
        }

        if (path == null) {
            showProblem("That folder is not on shared storage, so the game cannot read it with "
                    + "file calls. Move the game to internal storage (for example "
                    + "/sdcard/Games/ZeroHour) and choose it again.");
            refresh();
            return;
        }

        File folder = new File(path);
        GameFolderStore.remember(this, folder, name, tree);
        refresh();
        if (state == State.READY) {
            Toast.makeText(this, "Game folder ready", Toast.LENGTH_SHORT).show();
        } else {
            showProblem(GameBootstrap.messageFor(verdictOf(state)));
        }
    }

    // --- The transition to the game -------------------------------------------------------

    private void launchGame() {
        if (!resumed || launchInFlight) {
            Log.i(TAG, "the launcher is not in front, or already starting: not starting the game");
            return;
        }
        if (state != State.READY) {
            refresh();
            return;
        }
        if (!GameLaunchGate.beginLaunch()) {
            Log.i(TAG, "a game launch is already in flight: ignoring the second tap");
            return;
        }
        launchInFlight = true;
        // Before the engine: the folder must still be complete, and the directory the engine will
        // be rooted at must exist and be readable. A failure is a message with the exact path.
        GameBootstrap.Result prepared = GameBootstrap.prepare(this);
        if (!prepared.ok) {
            launchInFlight = false;
            GameLaunchGate.cancelLaunch();
            Log.e(TAG, "not starting the game: " + prepared.failure);
            showProblem(prepared.failure);
            refresh();
            return;
        }

        Intent intent = new Intent(this, NativeActivity.class);
        intent.putExtra(NativeActivity.EXTRA_INSTALL_ROOT, prepared.gameRoot.getAbsolutePath());
        try {
            startActivity(intent);
            setState(State.LAUNCHING, "");
            Log.i(TAG, "started the game at " + prepared.gameRoot.getAbsolutePath());
        } catch (RuntimeException e) {
            // The game could not be started (a broken manifest, a missing activity): say so and let
            // the player try again rather than leaving the launcher stuck on "starting".
            launchInFlight = false;
            GameLaunchGate.cancelLaunch();
            Log.e(TAG, "could not start the game", e);
            showProblem("Could not start the game: " + e.getMessage());
            refresh();
        }
    }

    // --- State -----------------------------------------------------------------------------

    /** Re-reads the folder and publishes what it says. */
    private void refresh() {
        if (launchInFlight) {
            // The game is starting: its folder is the one already checked, and re-rendering would
            // put the "Launch game" button back under the player's finger.
            return;
        }
        if (!hasFileAccess()) {
            setState(State.NEED_PERMISSION, "Zero Hour Reforged reads the game's folder by path, "
                    + "which needs \"All files access\".");
            return;
        }
        File source = GameFolderStore.sourceRoot(this);
        if (source == null) {
            setState(State.NO_FOLDER, "Choose the folder Command & Conquer Generals Zero Hour is "
                    + "installed in. Steam installs it beside the original Generals.");
            return;
        }
        if (!source.isDirectory() || !source.canRead()) {
            setState(State.NO_FOLDER, "The folder " + source.getAbsolutePath() + " is no longer "
                    + "readable. Choose it again.");
            return;
        }
        String name = displayName(source);
        GameFolderValidator.Verdict verdict = GameFolderStore.validation(this);
        switch (verdict.result) {
            case OK:
                File root = GameFolderStore.engineRoot(this);
                setState(State.READY, root != null
                        ? "The game will run from " + root.getAbsolutePath()
                        : "The game folder is ready.");
                break;
            case NO_ZERO_HOUR:
                setState(State.INVALID, GameBootstrap.messageFor(verdict.result) + "\n\nChosen: " + name);
                break;
            case NO_BASE_GAME:
            default:
                setState(State.NO_BASE_GAME, GameBootstrap.messageFor(verdict.result) + "\n\nChosen: " + name);
                break;
        }
    }

    /** The GameFolderValidator verdict that a state stands for, for its message. */
    private static GameFolderValidator.Result verdictOf(State state) {
        switch (state) {
            case INVALID:
                return GameFolderValidator.Result.NO_ZERO_HOUR;
            case NO_BASE_GAME:
                return GameFolderValidator.Result.NO_BASE_GAME;
            default:
                return GameFolderValidator.Result.OK;
        }
    }

    private String displayName(File source) {
        String stored = GameFolderStore.sourceName(this);
        if (stored != null && !stored.isEmpty()) {
            return stored;
        }
        String name = source.getName();
        return name != null && !name.isEmpty() ? name : source.getAbsolutePath();
    }

    private void setState(State next, String detailText) {
        state = next;
        detail = detailText != null ? detailText : "";
        render();
    }

    /** Publishes the current state to the views. Safe to call after the Activity is gone. */
    private void render() {
        if (destroyed || statusView == null) {
            return;
        }
        String status;
        String path = "";
        boolean canChoose = true;
        boolean canLaunch = false;
        boolean needPermission = state == State.NEED_PERMISSION;
        boolean launching = state == State.LAUNCHING;
        boolean hasFolder = GameFolderStore.sourceRoot(this) != null;

        switch (state) {
            case NEED_PERMISSION:
                status = "File access needed";
                canChoose = false;
                break;
            case NO_FOLDER:
                status = "No game folder chosen";
                break;
            case INVALID:
                status = "That folder is not a Zero Hour install";
                break;
            case NO_BASE_GAME:
                status = "The original Generals is missing";
                break;
            case READY:
                status = "Ready to play";
                canLaunch = true;
                File root = GameFolderStore.engineRoot(this);
                path = root != null ? root.getAbsolutePath() : "";
                break;
            case LAUNCHING:
            default:
                status = "Starting the game…";
                canChoose = false;
                break;
        }

        statusView.setText(status);
        detailView.setText(detail);
        detailView.setVisibility(detail.isEmpty() ? View.GONE : View.VISIBLE);
        pathView.setText(path);
        pathView.setVisibility(path.isEmpty() ? View.GONE : View.VISIBLE);
        progress.setVisibility(launching ? View.VISIBLE : View.GONE);
        chooseButton.setEnabled(canChoose);
        chooseButton.setText(hasFolder ? "Change folder" : "Choose game folder");
        launchButton.setVisibility(canLaunch ? View.VISIBLE : View.GONE);
        launchButton.setEnabled(canLaunch);
        permissionButton.setVisibility(needPermission ? View.VISIBLE : View.GONE);
        forgetButton.setVisibility(hasFolder && !launching ? View.VISIBLE : View.GONE);
    }

    // --- File access ----------------------------------------------------------------------

    /** Whether the app may read the picked folder by path ("All files access"). */
    private boolean hasFileAccess() {
        return Environment.isExternalStorageManager();
    }

    /** Opens the screen where "All files access" is granted, for this app only. */
    private void requestFileAccess() {
        try {
            startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                    Uri.parse("package:" + getPackageName())));
            Toast.makeText(this, "Allow \"All files access\" for Zero Hour Reforged",
                    Toast.LENGTH_LONG).show();
        } catch (RuntimeException e) {
            Log.e(TAG, "could not open the all-files settings", e);
            showProblem("Could not open the \"All files access\" settings. Open Settings, find "
                    + "Zero Hour Reforged, and allow file access there.");
        }
    }

    // --- Reporting ------------------------------------------------------------------------

    /** Reports a failure the player has to acknowledge. Always called on the UI thread. */
    private void showProblem(String message) {
        if (destroyed || message == null || message.isEmpty()) {
            return;
        }
        dismissProblem();
        problemDialog = new AlertDialog.Builder(this)
                .setTitle("Zero Hour Reforged")
                .setMessage(message)
                .setPositiveButton("OK", null)
                .create();
        problemDialog.show();
    }

    private void dismissProblem() {
        if (problemDialog != null) {
            problemDialog.dismiss();
            problemDialog = null;
        }
    }

    // --- The screen -----------------------------------------------------------------------

    private void buildUi() {
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(COLOR_BACKGROUND);
        scroll.setFillViewport(true);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(dp(24), dp(32), dp(24), dp(32));
        scroll.addView(root, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        TextView title = new TextView(this);
        title.setText("Zero Hour Reforged");
        title.setTextColor(COLOR_TEXT);
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 28);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        root.addView(title);

        TextView subtitle = new TextView(this);
        subtitle.setText("Android launcher");
        subtitle.setTextColor(COLOR_ACCENT);
        subtitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        subtitle.setLetterSpacing(0.12f);
        subtitle.setPadding(0, dp(2), 0, dp(20));
        root.addView(subtitle);

        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(dp(18), dp(18), dp(18), dp(18));
        GradientDrawable cardBackground = new GradientDrawable();
        cardBackground.setColor(COLOR_CARD);
        cardBackground.setCornerRadius(dp(12));
        card.setBackground(cardBackground);
        root.addView(card, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        statusView = new TextView(this);
        statusView.setTextColor(COLOR_TEXT);
        statusView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 19);
        statusView.setTypeface(Typeface.DEFAULT_BOLD);
        card.addView(statusView);

        detailView = new TextView(this);
        detailView.setTextColor(COLOR_MUTED);
        detailView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        detailView.setLineSpacing(dp(3), 1f);
        detailView.setPadding(0, dp(8), 0, 0);
        card.addView(detailView);

        pathView = new TextView(this);
        pathView.setTextColor(COLOR_ACCENT);
        pathView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        pathView.setTypeface(Typeface.MONOSPACE);
        pathView.setPadding(0, dp(10), 0, 0);
        pathView.setTextIsSelectable(true);
        card.addView(pathView);

        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setIndeterminate(true);
        LinearLayout.LayoutParams progressParams = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(4));
        progressParams.topMargin = dp(16);
        card.addView(progress, progressParams);

        chooseButton = addButton(root, "Choose game folder", true);
        chooseButton.setOnClickListener(v -> pickFolder());

        launchButton = addButton(root, "Launch game", true);
        launchButton.setOnClickListener(v -> launchGame());

        permissionButton = addButton(root, "Grant file access", true);
        permissionButton.setOnClickListener(v -> requestFileAccess());

        forgetButton = addButton(root, "Forget folder", false);
        forgetButton.setOnClickListener(v -> {
            GameFolderStore.clear(this);
            refresh();
        });

        TextView hint = new TextView(this);
        hint.setText("The game runs from your own Zero Hour install: nothing is copied. "
                + "\"All files access\" is what lets the game read that folder by path; this "
                + "sideloaded port declares no other storage permission.");
        hint.setTextColor(COLOR_MUTED);
        hint.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        hint.setLineSpacing(dp(3), 1f);
        hint.setPadding(0, dp(24), 0, 0);
        root.addView(hint);

        setContentView(scroll);
    }

    private Button addButton(LinearLayout parent, String text, boolean primary) {
        Button button = new Button(this);
        button.setText(text);
        button.setAllCaps(false);
        button.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        button.setTextColor(primary ? COLOR_BACKGROUND : COLOR_TEXT);
        GradientDrawable background = new GradientDrawable();
        background.setColor(primary ? COLOR_ACCENT : COLOR_CARD);
        background.setCornerRadius(dp(10));
        button.setBackground(background);
        button.setGravity(Gravity.CENTER);
        button.setMinHeight(dp(48));
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        params.topMargin = dp(12);
        parent.addView(button, params);
        return button;
    }

    private int dp(int value) {
        return (int) TypedValue.applyDimension(
                TypedValue.COMPLEX_UNIT_DIP, value, getResources().getDisplayMetrics());
    }
}

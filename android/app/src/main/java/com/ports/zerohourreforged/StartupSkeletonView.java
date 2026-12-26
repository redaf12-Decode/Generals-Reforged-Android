/*
 * StartupSkeletonView for Zero Hour Reforged (Android)
 * Copyright 2026 İlyas Akın
 * GPL-3.0-or-later
 */
package com.ports.zerohourreforged;

import android.animation.ValueAnimator;
import android.app.Activity;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.view.animation.LinearInterpolator;

import java.util.ArrayList;
import java.util.List;

/**
 * A skeleton of the load screen, drawn over the engine's surface while the game initialises.
 *
 * <p>SDL is given a black window and presents nothing until the engine has initialised and its load
 * screen draws, so the player otherwise stares at black for the whole start-up.  This view stands
 * in for that black: the app's name, the load screen's board in outline (the map's preview, a card
 * per seat, the tip and the load bar along the foot), each block a neutral placeholder with a
 * shimmer sweeping across it.  {@code NativeActivity} attaches it when the activity is created and
 * {@link #dismiss()}es it - a short crossfade - as soon as the engine reports that the real load
 * bar is on the display ({@link StartupHandoff}).
 *
 * <p>It is a plain {@link View}, like the touch overlays: {@code addContentView} puts it above SDL's
 * surface, the elevation keeps it above the shortcut buttons, and it consumes touches so a tap on
 * black does nothing until the game is ready.  Nothing here is per-frame beyond one gradient
 * translation: the geometry and the shader are built once in {@link #onSizeChanged}.
 */
final class StartupSkeletonView extends View {

    /** The graphite the launcher's dark scheme uses (BrandPalette.DarkBackground), duplicated here
     *  because a View needs a native colour rather than a Compose constant. */
    static final int BACKGROUND = 0xFF101215;

    private static final int BLOCK = 0xFF1C1F24;
    private static final int BAR_TRACK = 0xFF212429;
    private static final int TITLE = 0xFFE8C87C;
    private static final int EDGE = 0x332534FF;
    private static final int SHIMMER = 0x38FFFFFF;

    private static final long SHIMMER_MS = 1500L;
    private static final long HANDOFF_MS = 220L;

    private final Paint blockPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint barPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint edgePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint shimmerPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint titlePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Matrix shimmerMatrix = new Matrix();
    private final List<RectF> blocks = new ArrayList<>();

    private RectF bar;
    private RectF caption;
    private float corner;
    private float shimmerBand;
    private float shimmerPhase;
    private String title = "";

    private ValueAnimator shimmer;
    private boolean dismissing;

    private StartupSkeletonView(Context context) {
        super(context);
        blockPaint.setColor(BLOCK);
        barPaint.setColor(BAR_TRACK);
        edgePaint.setColor(EDGE);
        edgePaint.setStyle(Paint.Style.STROKE);
        shimmerPaint.setColor(SHIMMER);
        titlePaint.setColor(TITLE);
        titlePaint.setTextAlign(Paint.Align.CENTER);
        titlePaint.setTypeface(Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD));
        titlePaint.setLetterSpacing(0.12f);
        setClickable(true);
        setFocusable(false);
    }

    /** Builds the skeleton and puts it above everything on the game's surface. */
    static StartupSkeletonView attach(Activity activity) {
        StartupSkeletonView skeleton = new StartupSkeletonView(activity);
        activity.addContentView(skeleton, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        skeleton.bringToFront();
        skeleton.setElevation(2000f);
        return skeleton;
    }

    /** Crossfades the skeleton away and removes it; safe to call more than once. */
    void dismiss() {
        if (dismissing) {
            return;
        }
        dismissing = true;
        stopShimmer();
        if (getParent() == null) {
            return;
        }
        animate().alpha(0f).setDuration(HANDOFF_MS).withEndAction(this::detach).start();
    }

    private void detach() {
        ViewParent parent = getParent();
        if (parent instanceof ViewGroup) {
            ((ViewGroup) parent).removeView(this);
        }
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        title = getContext().getString(R.string.app_name)
                .toUpperCase(getContext().getResources().getConfiguration().getLocales().get(0));
        startShimmer();
    }

    @Override
    protected void onDetachedFromWindow() {
        stopShimmer();
        super.onDetachedFromWindow();
    }

    @Override
    protected void onSizeChanged(int width, int height, int oldWidth, int oldHeight) {
        super.onSizeChanged(width, height, oldWidth, oldHeight);
        buildGeometry(width, height);
    }

    /**
     * Lays the load screen's board out in outline, scaled to the display: the map preview in the
     * middle, a card per team on each wing, the tip and the load bar along the foot where the real
     * bar appears, so the crossfade lands the placeholder on the picture it was standing in for.
     */
    private void buildGeometry(int width, int height) {
        blocks.clear();
        if (width <= 0 || height <= 0) {
            return;
        }
        final float w = width;
        final float h = height;
        final float shortSide = Math.min(w, h);
        corner = shortSide * 0.018f;
        titlePaint.setTextSize(shortSide * 0.072f);

        blocks.add(new RectF(w * 0.38f, h * 0.235f, w * 0.62f, h * 0.258f));  // the wordmark's underline
        blocks.add(new RectF(w * 0.28f, h * 0.30f, w * 0.72f, h * 0.66f));     // the map preview

        final float cardLeft = w * 0.06f;
        final float cardRight = w * 0.23f;
        final float wingTop = h * 0.32f;
        final float wingBottom = h * 0.64f;
        final float gap = (wingBottom - wingTop) * 0.08f;
        final float cardHeight = ((wingBottom - wingTop) - gap * 2f) / 3f;
        for (int i = 0; i < 3; i++) {
            final float top = wingTop + i * (cardHeight + gap);
            blocks.add(new RectF(cardLeft, top, cardRight, top + cardHeight));            // left wing
            blocks.add(new RectF(w - cardRight, top, w - cardLeft, top + cardHeight));    // right wing
        }

        caption = new RectF(w * 0.40f, h * 0.725f, w * 0.60f, h * 0.75f);      // the tip
        bar = new RectF(w * 0.30f, h * 0.80f, w * 0.70f, h * 0.80f + shortSide * 0.032f);

        shimmerBand = w * 0.20f;
        rebuildShimmerShader();
    }

    private void rebuildShimmerShader() {
        if (shimmerBand <= 0) {
            return;
        }
        LinearGradient gradient = new LinearGradient(0f, 0f, shimmerBand, 0f,
                new int[]{Color.TRANSPARENT, SHIMMER, Color.TRANSPARENT},
                new float[]{0f, 0.5f, 1f}, Shader.TileMode.CLAMP);
        shimmerPaint.setShader(gradient);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (bar == null) {
            return;
        }
        canvas.drawColor(BACKGROUND);

        for (RectF block : blocks) {
            canvas.drawRoundRect(block, corner, corner, blockPaint);
        }

        // The load bar's well and its lit edge, as the real bar draws them, so the hand-off keeps the
        // foot of the screen where the player's eye already is.
        final float barRadius = bar.height() * 0.5f;
        canvas.drawRoundRect(bar, barRadius, barRadius, barPaint);
        edgePaint.setStrokeWidth(Math.max(1f, bar.height() * 0.10f));
        canvas.drawRoundRect(bar, barRadius, barRadius, edgePaint);
        canvas.drawRoundRect(caption, corner, corner, blockPaint);

        drawShimmer(canvas);

        if (!title.isEmpty()) {
            final float baseline = getHeight() * 0.20f;
            canvas.drawText(title, getWidth() * 0.5f, baseline, titlePaint);
        }
    }

    /** One highlight band, moved across the view and painted into every block's rounded shape. */
    private void drawShimmer(Canvas canvas) {
        if (shimmerPaint.getShader() == null || shimmerPhase <= 0f) {
            return;
        }
        final float travel = getWidth() + shimmerBand * 2f;
        shimmerMatrix.setTranslate(-shimmerBand + shimmerPhase * travel, 0f);
        shimmerPaint.getShader().setLocalMatrix(shimmerMatrix);
        for (RectF block : blocks) {
            canvas.drawRoundRect(block, corner, corner, shimmerPaint);
        }
        final float barRadius = bar.height() * 0.5f;
        canvas.drawRoundRect(bar, barRadius, barRadius, shimmerPaint);
        canvas.drawRoundRect(caption, corner, corner, shimmerPaint);
    }

    private void startShimmer() {
        if (shimmer != null || !ValueAnimator.areAnimatorsEnabled()) {
            return;
        }
        shimmer = ValueAnimator.ofFloat(0f, 1f);
        shimmer.setDuration(SHIMMER_MS);
        shimmer.setRepeatCount(ValueAnimator.INFINITE);
        shimmer.setInterpolator(new LinearInterpolator());
        shimmer.addUpdateListener(animation -> {
            shimmerPhase = ((Float) animation.getAnimatedValue()).floatValue();
            invalidate();
        });
        shimmer.start();
    }

    private void stopShimmer() {
        if (shimmer != null) {
            shimmer.cancel();
            shimmer = null;
        }
    }
}

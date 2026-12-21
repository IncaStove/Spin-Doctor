// SPDX-License-Identifier: GPL-2.0-or-later
package org.spindoctor.desktop;

import android.app.Activity;
import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.graphics.drawable.StateListDrawable;
import android.os.Build;
import android.view.Gravity;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.IOException;
import java.io.InputStream;

public final class MenuTheme {
    public static final int GOLD = 0xffffe4a0;
    public static final int PARCHMENT = 0xfff6ebce;
    private static final int BRASS = 0xff987437;
    private static final int DARK = 0xff0b0704;
    private static Bitmap artwork;

    private MenuTheme() {}

    public static Bitmap artwork(Context context) throws IOException {
        if (artwork == null) {
            try (InputStream in = context.getAssets().open("home.png")) {
                artwork = BitmapFactory.decodeStream(in);
                if (artwork == null) throw new IOException("Could not decode home.png");
            }
        }
        return artwork;
    }

    public static void frame(Canvas canvas, Paint paint, int w, int h, float scale) {
        if (w <= 0 || h <= 0) return;
        paint.setStyle(Paint.Style.STROKE);
        paint.setColor(0xff866936);
        paint.setStrokeWidth(2*scale);
        canvas.drawRect(10*scale,10*scale,w-10*scale,h-10*scale,paint);
        paint.setColor(0xff4e3a1c);
        paint.setStrokeWidth(scale);
        canvas.drawRect(18*scale,18*scale,w-18*scale,h-18*scale,paint);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(BRASS);
        canvas.drawCircle(10*scale,10*scale,4*scale,paint);
        canvas.drawCircle(10*scale,h-10*scale,4*scale,paint);
        canvas.drawCircle(w-10*scale,10*scale,4*scale,paint);
        canvas.drawCircle(w-10*scale,h-10*scale,4*scale,paint);
    }

    public static Drawable backdrop(Context context) {
        Bitmap atlas;
        try {
            atlas = artwork(context);
        } catch (IOException missing) {
            // The separately packaged custom-level add-on can run without the launcher atlas.
            atlas = null;
        }
        final Bitmap image = atlas;
        return new Drawable() {
            private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
            private final Rect source = new Rect(0,0,1536,1024);
            private final RectF target = new RectF();

            @Override public void draw(Canvas canvas) {
                Rect bounds = getBounds();
                int w = bounds.width(), h = bounds.height();
                canvas.save();
                canvas.clipRect(bounds);
                canvas.translate(bounds.left,bounds.top);
                canvas.drawColor(DARK);
                if (image != null) {
                    float crop = Math.max(w/1536f,h/1024f);
                    float x = (w-1536*crop)/2, y = (h-1024*crop)/2;
                    target.set(x,y,w-x,h-y);
                    canvas.drawBitmap(image,source,target,paint);
                }
                frame(canvas,paint,w,h,Math.min(w/1536f,h/684f));
                canvas.restore();
            }

            @Override public void setAlpha(int alpha) {}
            @Override public void setColorFilter(ColorFilter filter) {}
            @Override public int getOpacity() { return PixelFormat.OPAQUE; }
        };
    }

    public static void heading(TextView title) {
        title.setTextColor(GOLD);
        title.setTypeface(Typeface.SERIF, Typeface.BOLD);
    }

    public static LinearLayout screen(Activity owner, int maxWidthDp) {
        float density = owner.getResources().getDisplayMetrics().density;
        FrameLayout root = new FrameLayout(owner);
        root.setBackground(backdrop(owner));
        root.setOnApplyWindowInsetsListener((view, insets) -> {
            android.view.DisplayCutout cutout = Build.VERSION.SDK_INT >= 28 ? insets.getDisplayCutout() : null;
            view.setPadding(cutout == null ? 0 : cutout.getSafeInsetLeft(),
                cutout == null ? 0 : cutout.getSafeInsetTop(),
                cutout == null ? 0 : cutout.getSafeInsetRight(),
                cutout == null ? 0 : cutout.getSafeInsetBottom());
            return insets;
        });
        ScrollView scroll = new ScrollView(owner);
        scroll.setFillViewport(true);
        FrameLayout holder = new FrameLayout(owner);
        LinearLayout panel = new LinearLayout(owner) {
            @Override protected void onMeasure(int widthSpec, int heightSpec) {
                int width = Math.min(MeasureSpec.getSize(widthSpec), Math.round(maxWidthDp*density));
                super.onMeasure(MeasureSpec.makeMeasureSpec(width, MeasureSpec.EXACTLY), heightSpec);
            }
        };
        panel.setOrientation(LinearLayout.VERTICAL);
        int gutter = Math.round(24*density);
        panel.setPadding(gutter, Math.round(18*density), gutter, gutter);
        holder.addView(panel,new FrameLayout.LayoutParams(-1,-2,Gravity.TOP | Gravity.CENTER_HORIZONTAL));
        scroll.addView(holder,new ScrollView.LayoutParams(-1,-2));
        root.addView(scroll,new FrameLayout.LayoutParams(-1,-1));
        owner.setContentView(root);
        return panel;
    }

    public static void seedField(EditText field) {
        float density = field.getResources().getDisplayMetrics().density;
        StateListDrawable faces = new StateListDrawable();
        faces.addState(new int[]{android.R.attr.state_focused},
            face(density,0xff302015,0xff24160d,GOLD,2));
        faces.addState(new int[0],face(density,0xff302015,0xff24160d,BRASS,1));
        field.setBackgroundTintList(null);
        field.setBackground(faces);
        int pad = Math.round(12*density);
        field.setPadding(pad, pad, pad, pad);
        field.setTextColor(PARCHMENT);
        field.setHintTextColor(0xffd9b79b);
    }

    public static void button(Button button) {
        float density = button.getResources().getDisplayMetrics().density;
        StateListDrawable faces = new StateListDrawable();
        faces.addState(new int[]{-android.R.attr.state_enabled},
            face(density,0xff2f2119,0xff211610,0xff57432e,1));
        faces.addState(new int[]{android.R.attr.state_pressed},
            face(density,0xff805429,0xff3f2512,GOLD,2));
        faces.addState(new int[]{android.R.attr.state_focused},
            face(density,0xff62401f,0xff352214,GOLD,2));
        faces.addState(new int[0],face(density,0xff432a17,0xff25160d,BRASS,1));
        button.setAllCaps(false);
        button.setTextColor(new ColorStateList(new int[][]{{-android.R.attr.state_enabled},{}},
            new int[]{0xffab9676,PARCHMENT}));
        button.setTextSize(15);
        button.setTypeface(Typeface.SERIF, Typeface.BOLD);
        button.setStateListAnimator(null);
        button.setBackgroundTintList(null);
        button.setBackground(faces);
        int pad = Math.round(12*density);
        button.setPadding(pad,Math.round(4*density),pad,Math.round(4*density));
        button.setMinimumHeight(Math.round(45*density));
    }

    private static Drawable face(float density, int top, int bottom, int border, int thickness) {
        GradientDrawable face = new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM, new int[]{top,bottom});
        face.setCornerRadius(9*density);
        face.setStroke(Math.max(1,Math.round(thickness*density)),border);
        GradientDrawable trim = new GradientDrawable();
        trim.setCornerRadius(6*density);
        trim.setStroke(Math.max(1,Math.round(density)),border == GOLD ? 0xffad8549 : 0xff69502e);
        LayerDrawable layers = new LayerDrawable(new Drawable[]{face,trim});
        int inset = Math.round(3*density);
        layers.setLayerInset(1,inset,inset,inset,inset);
        return layers;
    }
}

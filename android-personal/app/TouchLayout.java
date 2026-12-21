// SPDX-License-Identifier: GPL-2.0-or-later
package org.spindoctor;

final class TouchLayout {
    static final int COUNT = 4;
    static final int DEFAULT_SIZE_DP = 64;
    static final int MIN_SIZE_DP = 48;
    static final int MAX_SIZE_DP = 92;
    static final int MIN_OPACITY = 20;

    static final class Frame {
        final int left, top, width, height;

        Frame(int left, int top, int width, int height) {
            this.left = left;
            this.top = top;
            this.width = width;
            this.height = height;
        }

        static Frame fit(int width, int height, boolean fill) {
            if (fill) return new Frame(0, 0, width, height);
            int fittedWidth = Math.min(width, height * 4 / 3);
            int fittedHeight = Math.min(height, fittedWidth * 3 / 4);
            return new Frame((width - fittedWidth) / 2, (height - fittedHeight) / 2,
                fittedWidth, fittedHeight);
        }
    }

    private final float[] x = new float[COUNT];
    private final float[] y = new float[COUNT];
    int size = DEFAULT_SIZE_DP;
    int opacity = 100;
    boolean leftHanded;
    boolean haptics;

    TouchLayout() {
        resetPositions();
    }

    void resetPositions() {
        java.util.Arrays.fill(x, -1f);
        java.util.Arrays.fill(y, -1f);
    }

    void setPosition(int index, float horizontal, float vertical) {
        if (horizontal < 0 || vertical < 0 || !Float.isFinite(horizontal) || !Float.isFinite(vertical)) {
            x[index] = y[index] = -1f;
        } else {
            x[index] = clamp(horizontal, 0, 1);
            y[index] = clamp(vertical, 0, 1);
        }
    }

    void move(int index, float centerX, float centerY, int width, int height) {
        if (width <= 0 || height <= 0) return;
        float horizontal = centerX / width;
        setPosition(index, clamp(leftHanded ? 1 - horizontal : horizontal, 0, 1),
            clamp(centerY / height, 0, 1));
    }

    float storedX(int index) { return x[index]; }
    float storedY(int index) { return y[index]; }

    int centerX(int index, int width, int height, int diameter, int margin, boolean fill) {
        int gutter = Frame.fit(width, height, fill).left;
        int edgeCenter = Math.round(Math.max(diameter / 2f + margin, gutter / 2f));
        if (index % 2 == 1) edgeCenter += diameter / 4;
        float center = x[index] >= 0 ? x[index] * width : (index < 2 ? edgeCenter : width - edgeCenter);
        int normal = boundedCenter(center, width, diameter);
        return leftHanded ? width - normal : normal;
    }

    int centerY(int index, int height, int diameter, int margin, int gap, int topInset) {
        float center = y[index] >= 0 ? y[index] * height
            : height - margin - diameter / 2f - (index % 2 == 0 ? diameter + gap : 0);
        int top = Math.min(topInset, Math.max(0, height - diameter * 2 - gap - margin));
        return boundedCenter(Math.max(top + diameter / 2f, center), height, diameter);
    }

    private static int boundedCenter(float center, int span, int diameter) {
        return Math.round(clamp(center, diameter / 2f, span - diameter / 2f));
    }

    static float clamp(float value, float low, float high) {
        return Math.max(low, Math.min(value, Math.max(low, high)));
    }
}

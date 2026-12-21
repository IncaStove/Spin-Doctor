// SPDX-License-Identifier: GPL-2.0-or-later
package org.spindoctor;

final class AudioBuffer {
    interface Writer { int write(short[] data, int offset, int length); }

    private final short[] data;
    private int start, size;

    AudioBuffer(int capacity) { data = new short[capacity]; }

    void append(short[] samples, int count) {
        if (count <= 0) return;
        int copied = Math.min(count, data.length);
        int discarded = Math.max(0, size + copied - data.length);
        start = (start + discarded) % data.length;
        size -= discarded;
        int end = (start + size) % data.length;
        int first = Math.min(copied, data.length - end);
        System.arraycopy(samples, count - copied, data, end, first);
        System.arraycopy(samples, count - copied + first, data, 0, copied - first);
        size += copied;
    }

    int drain(Writer writer) {
        while (size > 0) {
            int available = Math.min(size, data.length - start);
            int written = writer.write(data, start, available);
            if (written <= 0) return written;
            start = (start + written) % data.length;
            size -= written;
            if (written < available) return 0;
        }
        return 0;
    }

    void clear() { start = size = 0; }
}

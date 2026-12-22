package io.github.mcchinz.dqix;

import java.io.BufferedInputStream;
import java.io.EOFException;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.RandomAccessFile;
import java.util.zip.Adler32;

/** Applies an .xdelta patch (VCDIFF, RFC 3284, with xdelta3's checksums), like "xdelta3 -d -s source patch target".
 *  Patches with secondary compression (xdelta3 -S djw / lzma) aren't handled: they are refused. */
final class Vcdiff {
    interface Progress { void at(long written); }
    static final class BadPatch extends IOException { BadPatch(String s) { super(s); } }

    // the default code table: two instructions per code (type, size, mode)
    private static final int NOOP = 0, ADD = 1, RUN = 2, COPY = 3;
    private static final byte[][] T = new byte[256][6];
    static {
        int i = 0;
        put(i++, RUN, 0, 0, NOOP, 0, 0);
        for (int s = 0; s <= 17; s++) put(i++, ADD, s, 0, NOOP, 0, 0);
        for (int m = 0; m < 9; m++) { put(i++, COPY, 0, m, NOOP, 0, 0); for (int s = 4; s <= 18; s++) put(i++, COPY, s, m, NOOP, 0, 0); }
        for (int m = 0; m < 6; m++) for (int a = 1; a <= 4; a++) for (int s = 4; s <= 6; s++) put(i++, ADD, a, 0, COPY, s, m);
        for (int m = 6; m < 9; m++) for (int a = 1; a <= 4; a++) put(i++, ADD, a, 0, COPY, 4, m);
        for (int m = 0; m < 9; m++) put(i++, COPY, 4, m, ADD, 1, 0);
        if (i != 256) throw new AssertionError();
    }
    private static void put(int i, int t1, int s1, int m1, int t2, int s2, int m2) {
        T[i] = new byte[] { (byte) t1, (byte) s1, (byte) m1, (byte) t2, (byte) s2, (byte) m2 };
    }

    private static int byteOf(InputStream in) throws IOException { int b = in.read(); if (b < 0) throw new EOFException(); return b; }
    private static long num(InputStream in) throws IOException {
        long v = 0;
        for (int i = 0; i < 9; i++) { int b = byteOf(in); v = v << 7 | (b & 127); if ((b & 128) == 0) return v; }
        throw new BadPatch("The patch is damaged (a number too long).");
    }
    private static byte[] take(InputStream in, long n) throws IOException {
        if (n < 0 || n > (64 << 20)) throw new BadPatch("The patch is damaged (a part too big).");
        byte[] b = new byte[(int) n];
        for (int o = 0; o < b.length; ) { int r = in.read(b, o, b.length - o); if (r < 0) throw new EOFException(); o += r; }
        return b;
    }

    /** a section of a window, read from its start */
    private static final class Part {
        final byte[] b; int p;
        Part(byte[] b) { this.b = b; }
        int next() throws IOException { if (p >= b.length) throw new BadPatch("The patch is damaged."); return b[p++] & 255; }
        int num() throws IOException {
            long v = 0;
            for (int i = 0; i < 5; i++) { int x = next(); v = v << 7 | (x & 127); if ((x & 128) == 0) { if (v > Integer.MAX_VALUE) break; return (int) v; } }
            throw new BadPatch("The patch is damaged.");
        }
    }

    static void apply(File source, InputStream patchIn, File target, Progress progress) throws IOException {
        InputStream in = new BufferedInputStream(patchIn, 1 << 16);
        if (byteOf(in) != 0xD6 || byteOf(in) != 0xC3 || byteOf(in) != 0xC4 || byteOf(in) != 0) throw new BadPatch("That isn't an .xdelta patch.");
        int head = byteOf(in);
        if ((head & 1) != 0) throw new BadPatch("This patch is packed in a way the app can't read (secondary compression).");
        if ((head & 2) != 0) throw new BadPatch("This patch uses a code table of its own, which the app can't read.");
        if ((head & 4) != 0) take(in, num(in));
        long done = 0;
        try (RandomAccessFile src = new RandomAccessFile(source, "r"); RandomAccessFile out = new RandomAccessFile(target, "rw")) {
            out.setLength(0);
            int win;
            while ((win = in.read()) >= 0) {
                byte[] seg = new byte[0];
                if ((win & 3) == 3 || (win & ~7) != 0) throw new BadPatch("The patch is damaged (a window of an unknown kind).");
                if ((win & 3) != 0) {
                    long len = num(in), pos = num(in);
                    RandomAccessFile from = (win & 1) != 0 ? src : out;
                    if (len > (512 << 20) || pos + len > ((win & 1) != 0 ? src.length() : done)) throw new BadPatch("The patch wasn't made for this ROM (it is longer than yours).");
                    seg = new byte[(int) len];
                    from.seek(pos); from.readFully(seg);
                }
                num(in);                                                // (the length of the rest of the window)
                long tl = num(in);
                if (tl > (256 << 20)) throw new BadPatch("The patch is damaged (a window too big).");
                byte[] t = new byte[(int) tl];
                if (byteOf(in) != 0) throw new BadPatch("This patch is packed in a way the app can't read (secondary compression).");
                long dl = num(in), il = num(in), al = num(in);
                long want = -1;
                if ((win & 4) != 0) { want = 0; for (int i = 0; i < 4; i++) want = want << 8 | byteOf(in); }
                window(seg, t, new Part(take(in, dl)), new Part(take(in, il)), new Part(take(in, al)));
                if (want >= 0) {
                    Adler32 a = new Adler32(); a.update(t, 0, t.length);
                    if (a.getValue() != want) throw new BadPatch("The patch wasn't made for this ROM (another version or region, a trimmed or already patched file).");
                }
                out.seek(done); out.write(t);
                done += t.length;
                if (progress != null) progress.at(done);
            }
        }
        if (done == 0) throw new BadPatch("The patch is empty.");
    }

    private static void window(byte[] seg, byte[] t, Part data, Part inst, Part addr) throws IOException {
        int[] near = new int[4], same = new int[3 * 256];
        int slot = 0, p = 0;
        while (inst.p < inst.b.length) {
            byte[] c = T[inst.next()];
            for (int k = 0; k < 6; k += 3) {
                int type = c[k], size = c[k + 1], mode = c[k + 2];
                if (type == NOOP) continue;
                if (size == 0) size = inst.num();
                if (size > t.length - p) throw new BadPatch("The patch is damaged (too long).");
                if (type == ADD) {
                    if (size > data.b.length - data.p) throw new BadPatch("The patch is damaged.");
                    System.arraycopy(data.b, data.p, t, p, size); data.p += size; p += size;
                } else if (type == RUN) {
                    byte v = (byte) data.next();
                    for (int i = 0; i < size; i++) t[p++] = v;
                } else {
                    int here = seg.length + p, a;
                    if (mode == 0) a = addr.num();
                    else if (mode == 1) a = here - addr.num();
                    else if (mode < 6) a = near[mode - 2] + addr.num();
                    else a = same[(mode - 6) * 256 + addr.next()];
                    if (a < 0 || a >= here) throw new BadPatch("The patch is damaged (a copy from nowhere).");
                    near[slot] = a; slot = (slot + 1) & 3;
                    same[a % 768] = a;
                    int n = size;
                    if (a < seg.length) {
                        int m = Math.min(n, seg.length - a);
                        System.arraycopy(seg, a, t, p, m); p += m; a += m; n -= m;
                    }
                    for (int q = a - seg.length; n > 0; n--) t[p++] = t[q++];     // (may overlap what it writes)
                }
            }
        }
        if (p != t.length) throw new BadPatch("The patch is damaged (too short).");
    }
}

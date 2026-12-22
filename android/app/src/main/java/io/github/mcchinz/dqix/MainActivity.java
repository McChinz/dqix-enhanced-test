package io.github.mcchinz.dqix;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.res.AssetManager;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.OpenableColumns;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.BufferedInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.text.SimpleDateFormat;
import java.util.Arrays;
import java.util.Date;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/** The first screen: the player's games (each a ROM in a folder of its own, with its save and settings), adding one,
 *  patching one into a new one (.xdelta), and getting saves in and out. */
public class MainActivity extends Activity {
    static final String PLAY = "play";
    private static final int ADD_ROM = 1, PATCH = 2, IMPORT = 3, EXPORT = 4, LOG = 5;

    private final Handler ui = new Handler(Looper.getMainLooper());
    private LinearLayout list;
    private String target;                      // the game a file is being chosen for (its folder's name)
    private AlertDialog busy;
    private boolean working;

    private File games() { File f = new File(getExternalFilesDir(null), "games"); f.mkdirs(); return f; }
    private File rom(File g) { return new File(g, "data/dqix.nds"); }

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        if (b != null) target = b.getString("target");
        int p = dp(16);
        list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        list.setPadding(p, p, p, p);
        ScrollView s = new ScrollView(this);
        s.setFitsSystemWindows(true);
        s.addView(list);
        setContentView(s);
        if (b == null) playFrom(getIntent());
    }
    @Override protected void onSaveInstanceState(Bundle b) { super.onSaveInstanceState(b); b.putString("target", target); }
    @Override protected void onResume() { super.onResume(); if (!working) show(); }
    @Override protected void onNewIntent(Intent i) { super.onNewIntent(i); playFrom(i); }

    /** the game asked to be started again: once its old process is gone */
    private void playFrom(Intent i) {
        String d = i.getStringExtra(PLAY);
        if (d == null) return;
        i.removeExtra(PLAY);
        ui.postDelayed(() -> play(new File(d)), 900);
    }

    private int dp(int n) { return Math.round(n * getResources().getDisplayMetrics().density); }
    private void text(String t, int size, LinearLayout to) {
        TextView v = new TextView(this);
        v.setText(t); v.setTextSize(size); v.setPadding(0, dp(size > 16 ? 16 : 4), 0, dp(4));
        to.addView(v);
    }
    private Button button(String t, LinearLayout to, View.OnClickListener l) {
        Button v = new Button(this);
        v.setText(t); v.setAllCaps(false); v.setOnClickListener(l);
        to.addView(v);
        return v;
    }
    private LinearLayout row() {
        LinearLayout r = new LinearLayout(this);
        r.setOrientation(LinearLayout.HORIZONTAL);
        android.widget.HorizontalScrollView h = new android.widget.HorizontalScrollView(this);
        h.addView(r); list.addView(h);
        return r;
    }

    private void show() {
        list.removeAllViews();
        text("DQIX Enhanced for Android", 22, list);
        File[] all = games().listFiles(f -> rom(f).isFile());
        if (all == null) all = new File[0];
        Arrays.sort(all, (x, y) -> x.getName().compareToIgnoreCase(y.getName()));
        if (all.length == 0)
            text("Add your own Dragon Quest IX ROM to start: an .nds file, or a .zip with it inside. "
               + "The European or USA version works; for Water's Edition it has to be the European one, unpatched.", 15, list);
        Button first = null;
        for (File g : all) {
            text(g.getName() + "  (" + region(rom(g)) + ")", 18, list);
            LinearLayout r = row();
            Button b = button("Play", r, v -> play(g));
            if (first == null) first = b;
            button("Apply a patch", r, v -> pick(PATCH, g));
            button("Import a save", r, v -> pick(IMPORT, g));
            button("Export the save", r, v -> save(EXPORT, g, "dqix-" + g.getName().replaceAll("[^A-Za-z0-9]+", "-") + ".sav"));
            button("Export the log", r, v -> save(LOG, g, "dqix-log.txt"));
            button("Remove", r, v -> remove(g));
        }
        text("", 18, list);
        Button add = button("Add a ROM", list, v -> pick(ADD_ROM, null));
        (first != null ? first : add).requestFocus();
        text("In the game: Start + Select, or Back, opens the menu (screens, resolution, controls, snapshots). "
           + "For one screen: View > Single screen.", 14, list);
    }

    private static String region(File rom) {
        byte[] c = new byte[4];
        try (RandomAccessFile f = new RandomAccessFile(rom, "r")) { f.seek(12); f.readFully(c); } catch (IOException e) { return "?"; }
        String s = new String(c);
        return s.equals("YDQP") ? "Europe" : s.equals("YDQE") ? "USA" : s;
    }

    // ---- starting a game
    private void play(File g) {
        if (working || !rom(g).isFile()) return;
        try { assets("game", g); } catch (IOException e) { say("The game's files couldn't be written: " + e.getMessage()); return; }
        startActivity(new Intent(this, GameActivity.class).putExtra(GameActivity.DIR, g.getPath()));
    }
    /** the project's fonts and pictures go next to the ROM, once per version of the app */
    private void assets(String from, File g) throws IOException {
        File mark = new File(g, "data/app-version.txt");
        String now;
        try { now = String.valueOf(getPackageManager().getPackageInfo(getPackageName(), 0).lastUpdateTime); } catch (Exception e) { now = "?"; }
        byte[] was = new byte[40]; int n = 0;
        if (mark.isFile()) try (FileInputStream f = new FileInputStream(mark)) { n = Math.max(0, f.read(was)); }
        if (new String(was, 0, n).equals(now)) return;
        copyAssets(getAssets(), from, g);
        try (FileOutputStream f = new FileOutputStream(mark)) { f.write(now.getBytes()); }
    }
    private void copyAssets(AssetManager am, String from, File to) throws IOException {
        String[] in = am.list(from);
        if (in == null || in.length == 0) {
            try (InputStream i = am.open(from); OutputStream o = new FileOutputStream(to)) { copy(i, o, 0, null); }
            return;
        }
        to.mkdirs();
        for (String s : in) copyAssets(am, from + "/" + s, new File(to, s));
    }

    // ---- choosing files
    private void pick(int what, File g) {
        target = g == null ? null : g.getName();
        try { startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), what); }
        catch (android.content.ActivityNotFoundException e) { say("This device has no file chooser."); }
    }
    private void save(int what, File g, String name) {
        File f = what == LOG ? new File(g, "last-run.log") : saveFile(g);
        if (!f.isFile()) { say(what == LOG ? "No log yet: play first." : "No save yet: save in the game first."); return; }
        target = g.getName();
        try { startActivityForResult(new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                .setType(what == LOG ? "text/plain" : "application/octet-stream").putExtra(Intent.EXTRA_TITLE, name), what); }
        catch (android.content.ActivityNotFoundException e) { say("This device has no file chooser."); }
    }
    @Override protected void onActivityResult(int what, int result, Intent data) {
        super.onActivityResult(what, result, data);
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        Uri u = data.getData();
        File g = target == null ? null : new File(games(), target);
        if (what == ADD_ROM) work("Copying the ROM...", () -> addRom(u));
        else if (g == null) return;
        else if (what == PATCH) work("Applying the patch (a few minutes)...", () -> patch(g, u));
        else if (what == IMPORT) work("Importing the save...", () -> importSave(g, u));
        else {
            File f = what == LOG ? new File(g, "last-run.log") : saveFile(g);
            work("Saving...", () -> { try (InputStream i = new FileInputStream(f); OutputStream o = getContentResolver().openOutputStream(u, "wt")) { copy(i, o, 0, null); } return null; });
        }
    }
    private String nameOf(Uri u) {
        try (Cursor c = getContentResolver().query(u, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (c != null && c.moveToFirst() && c.getString(0) != null) return c.getString(0);
        } catch (RuntimeException e) { /* the file is still readable */ }
        return "";
    }

    // ---- the work, off the screen's thread; each returns what to tell the player (null: nothing)
    private interface Job { String run() throws IOException; }
    private void work(String title, Job j) {
        if (working) return;
        working = true;
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        busy = new AlertDialog.Builder(this).setMessage(title).setCancelable(false).show();
        new Thread(() -> {
            String r;
            try { r = j.run(); }
            catch (OutOfMemoryError e) { r = "There isn't enough memory for that."; }
            catch (IOException | RuntimeException e) { r = "That didn't work: " + (e.getMessage() == null ? e.toString() : e.getMessage()); }
            String say = r;
            ui.post(() -> {
                working = false;
                getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                if (busy != null && !isDestroyed()) busy.dismiss();
                busy = null;
                if (isDestroyed()) return;
                show();
                if (say != null) say(say);
            });
        }).start();
    }
    private void progress(String t) { ui.post(() -> { if (busy != null) busy.setMessage(t); }); }
    private void say(String t) { new AlertDialog.Builder(this).setMessage(t).setPositiveButton("OK", null).show(); }

    private interface Count { void at(long n); }
    private static long copy(InputStream i, OutputStream o, long most, Count c) throws IOException {
        byte[] b = new byte[1 << 20]; long n = 0, said = 0; int r;
        while ((r = i.read(b)) > 0) {
            o.write(b, 0, r); n += r;
            if (most > 0 && n > most) throw new IOException("the file is too big to be a DS game");
            if (c != null && n - said >= 16 << 20) { said = n; c.at(n); }
        }
        return n;
    }

    private File newGame(String name) {
        File f = new File(games(), name);
        for (int k = 2; f.exists(); k++) f = new File(games(), name + " " + k);
        return f;
    }
    /** null if it's a DQIX ROM the game can run, else what is wrong */
    private static String check(File rom) throws IOException {
        byte[] h = new byte[0x200], s = new byte[8];
        try (RandomAccessFile f = new RandomAccessFile(rom, "r")) {
            if (f.length() < 0x8000) return "That file is too small to be a DS game.";
            f.readFully(h);
            String c = new String(h, 12, 4);
            if (!c.equals("YDQE") && !c.equals("YDQP"))
                return c.equals("YDQJ") ? "That is the Japanese version. Only the USA and European ones work."
                                        : "That isn't a Dragon Quest IX ROM (or it is damaged).";
            long off = (h[0x20] & 255) | (h[0x21] & 255) << 8 | (h[0x22] & 255) << 16 | (long) (h[0x23] & 255) << 24;
            long used = (h[0x80] & 255) | (h[0x81] & 255) << 8 | (h[0x82] & 255) << 16 | (long) (h[0x83] & 255) << 24;
            if (off + 8 > f.length() || used > f.length()) return "That ROM is cut short: dump or copy it again.";
        }
        return null;
    }
    private String addRom(Uri u) throws IOException {
        File g = newGame("Dragon Quest IX"), tmp = new File(games(), "adding.tmp");
        try {
            Count c = n -> progress("Copying the ROM... " + (n >> 20) + " MB");
            try (BufferedInputStream in = new BufferedInputStream(getContentResolver().openInputStream(u), 1 << 16); OutputStream out = new FileOutputStream(tmp)) {
                in.mark(8);
                boolean zip = in.read() == 'P' && in.read() == 'K' && in.read() == 3 && in.read() == 4;
                in.reset();
                if (zip) {
                    ZipInputStream z = new ZipInputStream(in); ZipEntry e; boolean found = false;
                    while (!found && (e = z.getNextEntry()) != null) if (e.getName().toLowerCase(Locale.ROOT).endsWith(".nds")) { copy(z, out, 600L << 20, c); found = true; }
                    if (!found) return "There is no .nds file in that .zip.";
                } else copy(in, out, 600L << 20, c);
            }
            String wrong = check(tmp);
            if (wrong != null) return wrong;
            new File(g, "data").mkdirs();
            if (!tmp.renameTo(rom(g))) throw new IOException("the ROM couldn't be put in place");
            return null;
        } finally { tmp.delete(); }
    }
    /** a new game made from this one; the original stays */
    private String patch(File g, Uri u) throws IOException {
        String n = nameOf(u).toLowerCase(Locale.ROOT);
        File to = newGame(n.contains("water") ? "Water's Edition" : g.getName() + " (patched)"), tmp = new File(games(), "patching.tmp");
        try {
            try (InputStream in = getContentResolver().openInputStream(u)) {
                Vcdiff.apply(rom(g), in, tmp, done -> progress("Applying the patch... " + (done >> 20) + " MB"));
            }
            String wrong = check(tmp);
            if (wrong != null) return wrong;
            new File(to, "data").mkdirs();
            if (!tmp.renameTo(rom(to))) throw new IOException("the patched ROM couldn't be put in place");
            return "Done: \"" + to.getName() + "\" is in the list, with a save of its own. The game you patched is unchanged.";
        } finally { tmp.delete(); }
    }

    // ---- saves
    /** the save in use (Game > Save file > Save slots: runtime/saveslots.c) */
    private static File saveFile(File g) {
        File at = new File(g, "saves/active.txt");
        return new File(g, "dqix.sav");
    }
    private String importSave(File g, Uri u) throws IOException {
        byte[] b = new byte[0x10000]; int n = 0;
        try (InputStream in = getContentResolver().openInputStream(u)) { int r; while (n < b.length && (r = in.read(b, n, b.length - n)) > 0) n += r; }
        // a DS save of this game is 64 KB (DeSmuME's .dsv adds a footer after it) and has the game's mark in it
        if (n < b.length || !new String(b, "ISO-8859-1").contains("DRAGON QUEST IX")) return "That isn't a Dragon Quest IX save (a .sav or .dsv file).";
        File f = saveFile(g);
        if (f.isFile()) {
            File d = new File(g, "save-backups"); d.mkdirs();
            try (InputStream i = new FileInputStream(f); OutputStream o = new FileOutputStream(new File(d, "before-import-" + new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).format(new Date()) + ".sav"))) { copy(i, o, 0, null); }
        }
        try (OutputStream o = new FileOutputStream(f)) { o.write(b); }
        return "The save is in place. The one before it is kept in the game's save-backups folder.";
    }

    private void remove(File g) {
        new AlertDialog.Builder(this).setMessage("Remove \"" + g.getName() + "\" with its ROM, save and settings? This can't be undone. (Export the save first to keep it.)")
                .setPositiveButton("Remove", (d, w) -> { wipe(g); show(); }).setNegativeButton("Keep it", null).show();
    }
    private static void wipe(File f) {
        File[] in = f.listFiles();
        if (in != null) for (File x : in) wipe(x);
        f.delete();
    }
}

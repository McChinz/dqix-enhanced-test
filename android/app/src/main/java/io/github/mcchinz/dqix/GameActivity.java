package io.github.mcchinz.dqix;

import android.content.Intent;
import org.libsdl.app.SDLActivity;

/** The game: SDL runs libmain.so (runtime/mobile.c) in the folder it is given. */
public class GameActivity extends SDLActivity {
    static final String DIR = "dir";

    @Override protected String[] getLibraries() { return new String[] { "SDL2", "main" }; }
    @Override protected String[] getArguments() {
        String d = getIntent().getStringExtra(DIR);
        return new String[] { d == null ? getExternalFilesDir(null).getPath() : d };
    }
    /** From the game (runtime/mobile.c), which ends right after: the first screen starts it again. */
    public void restartGame() {
        startActivity(new Intent(this, MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP)
                .putExtra(MainActivity.PLAY, getIntent().getStringExtra(DIR)));
    }
}

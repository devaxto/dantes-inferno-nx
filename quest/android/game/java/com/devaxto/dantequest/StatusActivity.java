package com.devaxto.dantequest;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.widget.TextView;

import java.io.File;

/**
 * Launcher. Starts the game when default.xex is in the app game folder.
 * Otherwise it opens the headset session and shows where to copy the files.
 */
public class StatusActivity extends Activity {
    static {
        System.loadLibrary("openxr_loader");
        System.loadLibrary("dantequest");
    }

    private Thread statusThread;
    private boolean statusStarted;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        File game = new File(DanteQuestActivity.rootDir(this), "game");
        if (new File(game, "default.xex").isFile() && gameRuntimePresent()) {
            startActivity(new Intent(this, DanteQuestActivity.class));
            finish();
            return;
        }
        TextView text = new TextView(this);
        String message = "Dante Quest\n\nCopia default.xex, default.xexp e i file del gioco in:\n"
                + game.getAbsolutePath();
        if (new File(game, "default.xex").isFile()) {
            message += "\n\nI file ci sono. Installa l'APK del gioco, quello che contiene libmain.so.";
        }
        text.setText(message);
        text.setTextColor(0xFFFFFFFF);
        text.setPadding(48, 48, 48, 48);
        setContentView(text);
        if (nativeBeginStatus()) {
            statusStarted = true;
            statusThread = new Thread(() -> {
                while (!Thread.currentThread().isInterrupted()) nativeStatusFrame();
            }, "dante-status");
            statusThread.start();
        }
    }

    @Override
    protected void onDestroy() {
        if (statusThread != null) statusThread.interrupt();
        if (statusStarted) nativeShutdown();
        super.onDestroy();
    }

    private static boolean gameRuntimePresent() {
        try {
            System.loadLibrary("main");
            return true;
        } catch (UnsatisfiedLinkError missing) {
            return false;
        }
    }

    private native boolean nativeBeginStatus();
    private native void nativeStatusFrame();
    private native void nativeShutdown();
}

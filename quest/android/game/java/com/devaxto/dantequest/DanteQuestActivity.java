package com.devaxto.dantequest;

import android.os.Bundle;

import org.libsdl.app.SDLActivity;

import java.io.File;

/** Runs the recompiled game and lets the patched runtime present each frame in the headset. */
public class DanteQuestActivity extends SDLActivity {
    static {
        System.loadLibrary("openxr_loader");
        System.loadLibrary("dantequest");
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        nativeBeginGame();
        super.onCreate(savedInstanceState);
    }

    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL3", "main"};
    }

    @Override
    protected String[] getArguments() {
        File root = rootDir();
        File logs = new File(root, "logs");
        logs.mkdirs();
        new File(root, "userdata").mkdirs();
        new File(root, "cache").mkdirs();
        return new String[] {
            "--game_data_root=" + gameDir().getAbsolutePath(),
            "--user_data_root=" + new File(root, "userdata").getAbsolutePath(),
            "--cache_root=" + new File(root, "cache").getAbsolutePath(),
            "--log_file=" + new File(logs, "dantes_inferno.log").getAbsolutePath(),
            "--gpu_plugin=xenos",
            "--vfetch_oob_trace=false",
            "--vulkan_sparse_shared_memory=false",
            "--audio_maxqframes=32",
            "--video_mode_refresh_rate=60",
            "--present_effect=bilinear",
            "--show_fps_overlay=false",
        };
    }

    @Override
    public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        setRequestedOrientation(android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }

    static File rootDir(android.content.Context context) {
        File external = context.getExternalFilesDir(null);
        return external != null ? external : context.getFilesDir();
    }

    private File rootDir() {
        return rootDir(this);
    }

    private File gameDir() {
        return new File(rootDir(), "game");
    }

    private native boolean nativeBeginGame();
}

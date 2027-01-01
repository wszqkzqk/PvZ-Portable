/*
 * Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This file is part of PvZ-Portable.
 *
 * PvZ-Portable is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * PvZ-Portable is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with PvZ-Portable. If not, see <https://www.gnu.org/licenses/>.
 */

package io.github.wszqkzqk.pvzportable;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.res.AssetManager;
import android.os.Bundle;
import android.util.Log;
import android.view.View;
import android.widget.Button;
import android.widget.ProgressBar;
import android.widget.TextView;

import java.io.BufferedOutputStream;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * Start page: unpacks the game data if the package carries it, then lets the player choose the rules.
 */
public class LauncherActivity extends Activity {
    private static final String TAG = "Launcher";
    private static final String BUNDLE = "game"; // assets/game, see bundledGameDir in build.gradle

    private Button btnOriginal;
    private Button btnPlus95;
    private Button btnManage;
    private ProgressBar progressBar;
    private TextView statusText;
    private boolean mUnpacking;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_launcher);
        btnOriginal = findViewById(R.id.btn_original);
        btnPlus95 = findViewById(R.id.btn_plus95);
        btnManage = findViewById(R.id.btn_manage);
        progressBar = findViewById(R.id.launcher_progress);
        statusText = findViewById(R.id.launcher_status);

        btnOriginal.setOnClickListener(v -> play(false));
        btnPlus95.setOnClickListener(v -> play(true));
        btnManage.setOnClickListener(v -> startActivity(new Intent(this, ResourceImportActivity.class)));
        unpackIfNeeded();
    }

    private void play(boolean plus95) {
        startActivity(new Intent(this, PvZPortableActivity.class).putExtra(PvZPortableActivity.EXTRA_PLUS95, plus95));
    }

    private void setUnpacking(boolean unpacking) {
        mUnpacking = unpacking;
        btnOriginal.setEnabled(!unpacking);
        btnPlus95.setEnabled(!unpacking);
        btnManage.setEnabled(!unpacking);
        progressBar.setVisibility(unpacking ? View.VISIBLE : View.GONE);
        statusText.setText(unpacking ? getString(R.string.launcher_unpacking) : "");
    }

    /** Once per installed version, so that an update also replaces the data. */
    private void unpackIfNeeded() {
        final File dir = getExternalFilesDir(null);
        final SharedPreferences prefs = getSharedPreferences("launcher", MODE_PRIVATE);
        final long installed;
        try {
            if (dir == null || getAssets().list(BUNDLE).length == 0) return;
            installed = getPackageManager().getPackageInfo(getPackageName(), 0).lastUpdateTime;
        } catch (Exception e) {
            return;
        }
        if (prefs.getLong("unpacked", 0) == installed && new File(dir, "main.pak").exists()) return;

        setUnpacking(true);
        new Thread(() -> {
            String error = null;
            try {
                copyAssets(getAssets(), BUNDLE, dir);
                prefs.edit().putLong("unpacked", installed).commit();
            } catch (IOException e) {
                Log.e(TAG, "Unpacking failed", e);
                error = getString(R.string.import_failed, e.getMessage());
            }
            final String message = error;
            runOnUiThread(() -> {
                setUnpacking(false);
                if (message != null) statusText.setText(message);
            });
        }).start();
    }

    private static void copyAssets(AssetManager assets, String path, File dest) throws IOException {
        String[] children = assets.list(path);
        if (children != null && children.length > 0) {
            if (!dest.isDirectory() && !dest.mkdirs()) throw new IOException(dest.getPath());
            for (String child : children) copyAssets(assets, path + "/" + child, new File(dest, child));
            return;
        }
        File part = new File(dest.getPath() + ".part"); // never leaves half a file under the real name
        try (InputStream is = assets.open(path);
             OutputStream os = new BufferedOutputStream(new FileOutputStream(part))) {
            byte[] buf = new byte[1 << 16];
            int len;
            while ((len = is.read(buf)) > 0) os.write(buf, 0, len);
        } catch (FileNotFoundException e) {
            return; // an empty directory
        }
        dest.delete();
        if (!part.renameTo(dest)) throw new IOException(dest.getPath());
    }

    @Override
    public void onBackPressed() {
        if (!mUnpacking) super.onBackPressed();
    }
}

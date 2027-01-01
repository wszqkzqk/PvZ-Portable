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
import android.os.Build;
import android.os.Bundle;
import android.os.SystemClock;

import java.io.File;

// Runs in :relaunch so it stays foreground-eligible under Android 12L+ background
// activity launch restrictions while the main process saves and exits.
public class RelaunchActivity extends Activity {
    public static final String EXTRA_PID = "pid";
    public static final String EXTRA_INTENT = "intent";

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        final int pid = getIntent().getIntExtra(EXTRA_PID, -1);
        final Intent relaunch;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU)
            relaunch = getIntent().getParcelableExtra(EXTRA_INTENT, Intent.class);
        else
            relaunch = getIntent().getParcelableExtra(EXTRA_INTENT);

        if (relaunch == null) {
            finish();
            return;
        }

        new Thread(() -> {
            long deadline = SystemClock.elapsedRealtime() + 10000;
            while (pid > 0 && new File("/proc/" + pid).exists() && SystemClock.elapsedRealtime() < deadline) {
                try {
                    Thread.sleep(50);
                } catch (InterruptedException e) {
                    Thread.currentThread().interrupt();
                    break;
                }
            }
            runOnUiThread(() -> {
                if (isFinishing() || isDestroyed())
                    return;
                if (pid <= 0 || !new File("/proc/" + pid).exists())
                    startActivity(relaunch);
                finish();
            });
        }).start();
    }
}

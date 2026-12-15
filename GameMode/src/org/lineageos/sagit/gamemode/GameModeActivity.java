// SPDX-License-Identifier: Apache-2.0
package org.lineageos.sagit.gamemode;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.GameManager;
import android.app.GameModeInfo;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.graphics.Insets;
import android.os.Bundle;
import android.provider.Settings;
import android.view.Window;
import android.view.WindowInsets;
import android.widget.ListView;
import android.widget.SimpleAdapter;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;
import android.widget.Toolbar;

import java.text.Collator;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Current-user settings only. Neither packages nor modes are accepted from intents. */
public final class GameModeActivity extends Activity {
    private static final String DND = "sagit_game_dnd";
    private static final int[] MODES = {GameManager.GAME_MODE_BATTERY,
            GameManager.GAME_MODE_STANDARD, GameManager.GAME_MODE_PERFORMANCE};
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private GameManager games;
    private Switch dnd;
    private ListView list;
    private TextView status;
    private String[] names;
    private int generation;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        setContentView(R.layout.game_modes);
        findViewById(R.id.root).setOnApplyWindowInsetsListener((view, insets) -> {
            Insets bars = insets.getInsets(WindowInsets.Type.systemBars()
                    | WindowInsets.Type.displayCutout());
            view.setPadding(bars.left, bars.top, bars.right, bars.bottom);
            return insets;
        });
        Toolbar toolbar = findViewById(R.id.toolbar);
        toolbar.setNavigationOnClickListener(view -> finish());
        dnd = findViewById(R.id.dnd);
        status = findViewById(R.id.status);
        list = findViewById(R.id.list);
        list.setEmptyView(status);
        names = new String[]{getString(R.string.battery), getString(R.string.balanced),
                getString(R.string.performance)};
        games = getSystemService(GameManager.class);
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (games == null) {
            status.setText(R.string.unavailable);
            dnd.setEnabled(false);
            return;
        }
        refreshDnd();
        refreshGames();
    }

    @Override
    protected void onDestroy() {
        generation++;
        worker.shutdownNow();
        super.onDestroy();
    }

    private void refreshDnd() {
        dnd.setOnCheckedChangeListener(null);
        dnd.setChecked(Settings.Secure.getInt(getContentResolver(), DND, 0) == 1);
        dnd.setOnCheckedChangeListener((button, enabled) -> {
            if (!enabled) {
                saveDnd(false);
                return;
            }
            refreshDnd();
            new AlertDialog.Builder(this).setTitle(R.string.dnd).setMessage(R.string.confirm_dnd)
                    .setNegativeButton(android.R.string.cancel, null)
                    .setPositiveButton(R.string.allow, (dialog, which) -> saveDnd(true)).show();
        });
    }

    private void saveDnd(boolean enabled) {
        try {
            if (!Settings.Secure.putInt(getContentResolver(), DND, enabled ? 1 : 0)) failed();
        } catch (SecurityException e) {
            failed();
        }
        refreshDnd();
    }

    private int indexOf(int mode) {
        for (int i = 0; i < MODES.length; i++) {
            if (MODES[i] == mode) return i;
        }
        return -1;
    }

    private void refreshGames() {
        int token = ++generation;
        worker.execute(() -> {
            List<Map<String, String>> rows = new ArrayList<>();
            HashSet<String> seen = new HashSet<>();
            PackageManager pm = getPackageManager();
            Intent query = new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER);
            try {
                for (ResolveInfo entry : pm.queryIntentActivities(query,
                        PackageManager.ResolveInfoFlags.of(0))) {
                    if (Thread.currentThread().isInterrupted()) return;
                    ApplicationInfo app = entry.activityInfo.applicationInfo;
                    if (app.category != ApplicationInfo.CATEGORY_GAME
                            || !seen.add(app.packageName)) continue;
                    GameModeInfo info = games.getGameModeInfo(app.packageName);
                    if (info == null) continue;
                    int index = indexOf(info.getActiveGameMode());
                    String mode = index < 0 ? getString(R.string.custom) : names[index];
                    String label = app.loadLabel(pm).toString().replaceAll("[\\r\\n]", " ");
                    rows.add(Map.of("label", label, "package", app.packageName, "summary",
                            getString(R.string.game_summary, mode, app.packageName)));
                }
            } catch (SecurityException e) {
                runOnUiThread(() -> {
                    if (token != generation) return;
                    list.setAdapter(null);
                    status.setText(R.string.unavailable);
                });
                return;
            }
            Collator collator = Collator.getInstance();
            rows.sort((a, b) -> collator.compare(a.get("label"), b.get("label")));
            runOnUiThread(() -> {
                if (token != generation) return;
                status.setText(R.string.empty);
                list.setAdapter(new SimpleAdapter(this, rows, android.R.layout.simple_list_item_2,
                        new String[]{"label", "summary"},
                        new int[]{android.R.id.text1, android.R.id.text2}));
                list.setOnItemClickListener((parent, view, position, id) ->
                        chooseMode(rows.get(position).get("package")));
            });
        });
    }

    private void chooseMode(String packageName) {
        try {
            GameModeInfo info = games.getGameModeInfo(packageName);
            if (info != null) {
                new AlertDialog.Builder(this).setTitle(packageName)
                        .setSingleChoiceItems(names, indexOf(info.getActiveGameMode()),
                                (dialog, which) -> {
                                    dialog.dismiss();
                                    setMode(packageName, MODES[which]);
                                })
                        .setNegativeButton(android.R.string.cancel, null).show();
                return;
            }
        } catch (SecurityException e) {
            failed();
        }
        refreshGames();
    }

    private void setMode(String packageName, int mode) {
        try {
            games.setGameMode(packageName, mode);
            GameModeInfo updated = games.getGameModeInfo(packageName);
            if (updated == null || updated.getActiveGameMode() != mode) failed();
        } catch (SecurityException e) {
            failed();
        }
        refreshGames();
    }

    private void failed() {
        Toast.makeText(this, R.string.failed, Toast.LENGTH_SHORT).show();
    }
}

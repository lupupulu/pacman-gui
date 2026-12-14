package io.github.lupupulu.pacman_gui;

import android.content.Intent;
import android.content.ActivityNotFoundException;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.net.Uri;
import java.nio.charset.StandardCharsets;
import java.util.HashSet;
import org.libsdl.app.SDLActivity;

public final class PackageActivity extends SDLActivity {
    // 只查询提供启动入口的应用，不申请读取整个设备软件清单的权限。
    public byte[] packages() {
        PackageManager pm = getPackageManager();
        Intent launcher = new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER);
        StringBuilder rows = new StringBuilder();
        HashSet<String> seen = new HashSet<>();
        for (ResolveInfo app : pm.queryIntentActivities(launcher, 0)) {
            String id = app.activityInfo.packageName;
            if (!seen.add(id) || id.equals(getPackageName())) continue;
            try {
                PackageInfo info = pm.getPackageInfo(id, 0);
                String label = pm.getApplicationLabel(info.applicationInfo).toString();
                rows.append(id).append('\t').append(label.replaceAll("[\\t\\r\\n]", " "))
                    .append('\t').append(info.versionName == null ? "-" : info.versionName)
                    .append('\n');
            } catch (PackageManager.NameNotFoundException ignored) {
                // 枚举过程中应用可能已被移除。
            }
        }
        return rows.toString().getBytes(StandardCharsets.UTF_8);
    }

    public boolean manage(byte[] target, int action) {
        String id = new String(target, StandardCharsets.UTF_8);
        if (action == 2) {
            startActivity(new Intent(Intent.ACTION_DELETE, Uri.fromParts("package", id, null)));
            return true;
        }
        String path = action == 0 ? "search?q=" : "details?id=";
        String query = path + Uri.encode(id);
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse("market://" + query)));
        } catch (ActivityNotFoundException missing) {
            startActivity(new Intent(Intent.ACTION_VIEW,
                Uri.parse("https://play.google.com/store/apps/" + query)));
        }
        return true;
    }
}

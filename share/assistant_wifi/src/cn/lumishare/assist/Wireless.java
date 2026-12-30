// SPDX-License-Identifier: GPL-3.0-only
package cn.lumishare.assist;

import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.provider.Settings;

final class Wireless {
    // Resolve a system Activity before attaching any credentials. Never fall
    // through to an app chooser or a third-party handler for a settings action.
    static Intent system(Context ctx,String action){
        Intent intent=new Intent(action);
        ResolveInfo match=ctx.getPackageManager().resolveActivity(intent,
                PackageManager.MATCH_DEFAULT_ONLY|PackageManager.MATCH_SYSTEM_ONLY);
        if(match==null || match.activityInfo==null || !match.activityInfo.exported ||
           "android".equals(match.activityInfo.packageName))return null;
        return intent.setClassName(match.activityInfo.packageName,match.activityInfo.name);
    }
    static Intent panel(Context ctx){
        Intent i=system(ctx,Settings.Panel.ACTION_WIFI);
        if(i==null)i=system(ctx,Settings.ACTION_WIFI_SETTINGS);
        return i;
    }
}

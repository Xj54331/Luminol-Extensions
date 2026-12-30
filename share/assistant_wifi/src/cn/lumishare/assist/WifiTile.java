// SPDX-License-Identifier: GPL-3.0-only
package cn.lumishare.assist;

import android.app.PendingIntent;
import android.content.Intent;
import android.os.Build;
import android.service.quicksettings.Tile;
import android.service.quicksettings.TileService;
import android.widget.Toast;

public final class WifiTile extends TileService {
    @Override public void onStartListening(){
        super.onStartListening();
        Tile tile=getQsTile();
        if(tile!=null){
            tile.setState(Tile.STATE_INACTIVE);
            tile.setSubtitle("打开面板");
            tile.updateTile();
        }
    }
    @Override public void onClick(){
        super.onClick();
        if(isLocked())unlockAndRun(this::open);else open();
    }
    @SuppressWarnings("deprecation")
    private void open(){
        try{
            Intent i=Wireless.panel(this);
            if(i!=null){
                i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                if(Build.VERSION.SDK_INT>=34)
                    startActivityAndCollapse(PendingIntent.getActivity(this,72,i,PendingIntent.FLAG_IMMUTABLE));
                else startActivityAndCollapse(i);
                return;
            }
        }catch(RuntimeException ignored){}
        Toast.makeText(this,"请从系统设置打开 Wi-Fi。",Toast.LENGTH_SHORT).show();
    }
}

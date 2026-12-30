// SPDX-License-Identifier: GPL-3.0-only
package cn.lumishare.assist;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.wifi.WifiNetworkSuggestion;
import android.os.Bundle;
import android.provider.Settings;
import android.text.InputType;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.view.inputmethod.EditorInfo;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.util.ArrayList;

public final class MainActivity extends Activity {
    private static final int SAVE=72, YELLOW=0xffffd047, INK=0xff101216, FACE=0xff1d2027,
        WHITE=0xfffafbff, MUTED=0xffb8bfca, MINT=0xff72e6c6;
    private EditText name,secret;
    private TextView result;
    private Button save;
    private boolean pending;
    private int dp(int d){return Math.round(getResources().getDisplayMetrics().density*d);}
    private GradientDrawable shape(int color,int radius){
        GradientDrawable s=new GradientDrawable();s.setColor(color);s.setCornerRadius(dp(radius));return s;
    }
    private <T extends View>T add(LinearLayout box,T view,int top){
        LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(-1,-2);
        lp.topMargin=dp(top);box.addView(view,lp);return view;
    }
    private TextView text(LinearLayout box,String value,int sp,int color,int top){
        TextView t=new TextView(this);
        t.setText(value);t.setTextSize(sp);t.setTextColor(color);
        t.setLineSpacing(dp(4),1);
        if(sp>=19)t.setTypeface(Typeface.create("sans-serif-medium",Typeface.NORMAL));
        return add(box,t,top);
    }
    private Button action(LinearLayout box,String title,int color,Runnable task){
        Button b=new Button(this);
        b.setAllCaps(false);b.setText(title);b.setTextColor(color==YELLOW?INK:WHITE);
        b.setBackground(shape(color,15));b.setMinHeight(dp(52));b.setTextSize(16);
        b.setFilterTouchesWhenObscured(true);b.setOnClickListener(v->task.run());
        return add(box,b,12);
    }
    private EditText field(LinearLayout box,String title,boolean password){
        EditText e=new EditText(this);
        e.setSingleLine();e.setHint(title);e.setHintTextColor(MUTED);e.setTextColor(WHITE);
        e.setTextSize(16);e.setBackground(shape(INK,11));e.setPadding(dp(14),dp(13),dp(14),dp(13));
        e.setInputType(InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS|
            (password?InputType.TYPE_TEXT_VARIATION_PASSWORD:InputType.TYPE_TEXT_VARIATION_NORMAL));
        e.setImeOptions(EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING|
            (password?EditorInfo.IME_ACTION_DONE:EditorInfo.IME_ACTION_NEXT));
        e.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO);
        e.setImportantForContentCapture(View.IMPORTANT_FOR_CONTENT_CAPTURE_NO);
        e.setSaveEnabled(false);e.setFilterTouchesWhenObscured(true);
        return add(box,e,10);
    }
    @Override protected void onCreate(Bundle state){
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        getWindow().setDecorFitsSystemWindows(false);
        ScrollView scroll=new ScrollView(this);
        scroll.setOnApplyWindowInsetsListener((v,insets)->{
            android.graphics.Insets p=insets.getInsets(WindowInsets.Type.systemBars()|
                WindowInsets.Type.displayCutout()|WindowInsets.Type.ime());
            v.setPadding(p.left,p.top,p.right,p.bottom);return WindowInsets.CONSUMED;
        });
        LinearLayout body=new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(dp(22),dp(22),dp(22),dp(30));body.setFocusableInTouchMode(true);
        scroll.addView(body);setContentView(scroll);
        text(body,"//   S5  互传助手",21,YELLOW,0);
        text(body,"推荐  ·  手机系统扫码",24,WHITE,26);
        text(body,"在相机的互传页按 DISP 显示连接码，用手机系统扫一扫。选中相机网络后，若提示无互联网，选择继续使用。",15,MUTED,8);
        action(body,"打开系统 Wi-Fi 面板",YELLOW,this::panel);
        result=text(body,"请在系统面板确认当前网络，再打开小米互传接收照片。",14,MINT,14);
        result.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        LinearLayout form=new LinearLayout(this);form.setOrientation(LinearLayout.VERTICAL);
        form.setBackground(shape(FACE,21));form.setPadding(dp(16),dp(16),dp(16),dp(18));
        add(body,form,22);
        text(form,"手动保存相机网络",19,WHITE,0);
        text(form,"仅在扫码不便时填写。请核对相机屏幕，只保存你自己的网络。",14,MUTED,5);
        name=field(form,"相机 Wi-Fi 名称",false);
        secret=field(form,"WPA2 密码",true);
        save=action(form,"交给系统保存并尝试连接",0xff383e49,this::submit);
        text(form,"系统确认后保存。助手不保留密码，也不检测连接状态。",13,MUTED,12);
        text(body,"快捷入口",17,WHITE,22);
        text(body,"下拉控制中心，编辑快捷开关，添加「S5 Wi-Fi」。轻点即可打开系统 Wi-Fi 面板。",14,MUTED,7);
        body.requestFocus();
    }
    @Override protected void onPause(){clear();super.onPause();}
    private void clear(){secret.getText().clear();name.getText().clear();}
    private void show(String text){
        result.setText(text);result.post(()->result.requestRectangleOnScreen(
            new android.graphics.Rect(0,0,result.getWidth(),result.getHeight()),false));
    }
    private void panel(){
        try{
            Intent i=Wireless.panel(this);
            if(i!=null){startActivity(i);return;}
        }catch(RuntimeException ignored){}
        show("请在系统设置中手动打开 Wi-Fi。");
    }
    @SuppressWarnings("deprecation")
    private void submit(){
        if(pending)return;
        String network=name.getText().toString();
        if(!Format.ssid(network)){name.setError("网络名称须为 1 至 32 字节");return;}
        if(!Format.key(secret.getText())){secret.setError("请输入 8 至 63 位英文、数字或符号");return;}
        try{
            Intent i=Wireless.system(this,Settings.ACTION_WIFI_ADD_NETWORKS);
            if(i==null){show("本机未提供保存入口，请用系统扫码或 Wi-Fi 面板。");return;}
            ArrayList<WifiNetworkSuggestion> list=new ArrayList<>();
            list.add(new WifiNetworkSuggestion.Builder().setSsid(network)
                .setWpa2Passphrase(secret.getText().toString()).setIsInitialAutojoinEnabled(true).build());
            i.putParcelableArrayListExtra(Settings.EXTRA_WIFI_NETWORK_LIST,list);
            pending=true;save.setEnabled(false);
            startActivityForResult(i,SAVE);
        }catch(RuntimeException e){
            pending=false;save.setEnabled(true);show("无法提交配置，请改用系统扫码或 Wi-Fi 面板。");
        }finally{clear();}
    }
    @Override protected void onActivityResult(int request,int code,Intent data){
        super.onActivityResult(request,code,data);
        if(request!=SAVE)return;
        pending=false;save.setEnabled(true);
        if(code!=RESULT_OK){show("本次未确认保存，可用系统扫码连接。");return;}
        try{
            ArrayList<Integer> codes=data==null?null:data.getIntegerArrayListExtra(Settings.EXTRA_WIFI_NETWORK_RESULT_LIST);
            if(codes!=null && codes.size()==1){
                int status=codes.get(0);
                if(status==Settings.ADD_WIFI_RESULT_SUCCESS){show("系统已保存。请在 Wi-Fi 面板确认当前网络。");return;}
                if(status==Settings.ADD_WIFI_RESULT_ALREADY_EXISTS){show("系统中已有此网络。请在 Wi-Fi 面板核对并选择。");return;}
                if(status==Settings.ADD_WIFI_RESULT_ADD_OR_UPDATE_FAILED){show("未能保存，请核对相机网络信息或改用扫码。");return;}
            }
        }catch(RuntimeException ignored){}
        show("未收到明确保存结果，请在系统 Wi-Fi 面板核对。");
    }
}

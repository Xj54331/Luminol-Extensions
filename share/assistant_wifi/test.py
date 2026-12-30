# SPDX-License-Identifier: GPL-3.0-only
"""Offline checks. No radio, secrets or device access."""
from pathlib import Path
import argparse,subprocess,zipfile,tempfile,xml.etree.ElementTree as ET
root=Path(__file__).resolve().parent
p=argparse.ArgumentParser()
p.add_argument('--jdk',type=Path,default=Path(''))
p.add_argument('--apk',type=Path,default=root/'S5-Share-Assistant-0.7.2.apk')
args=p.parse_args()
if not __debug__:raise SystemExit('assertions required')
ns='{http://schemas.android.com/apk/res/android}'
m=ET.parse(root/'AndroidManifest.xml').getroot()
assert m.get('package')=='cn.lumishare.assist' and m.get(ns+'versionCode')=='72'
assert not any(n.tag.startswith('uses-permission') for n in m)
a=m.find('application')
assert a.get(ns+'allowBackup')=='false'
assert not a.findall('receiver') and not a.findall('provider')
tiles=a.findall('service')
assert len(tiles)==1 and tiles[0].get(ns+'permission')=='android.permission.BIND_QUICK_SETTINGS_TILE'
src=root/'src/cn/lumishare/assist'
java=''.join(f.read_text(encoding='utf8') for f in src.glob('*.java'))
for api in ['MATCH_SYSTEM_ONLY','setClassName','ACTION_WIFI_ADD_NETWORKS','EXTRA_WIFI_NETWORK_RESULT_LIST','ACTION_WIFI_SETTINGS','Panel.ACTION_WIFI','FLAG_SECURE','setSaveEnabled(false)','startActivityAndCollapse','FLAG_IMMUTABLE']:
    assert api in java,api
for api in ['SharedPreferences','android.util.Log','java.net.','android.bluetooth','addNetworkSuggestions','openFileOutput','startForeground','postDelayed','java.io.','setWifiEnabled']:
    assert api not in java,api
with zipfile.ZipFile(args.apk) as z:
    assert z.testzip() is None
    assert all(k in z.namelist() for k in ['AndroidManifest.xml','classes.dex','resources.arsc'])
    assert all(k.startswith(('META-INF/','res/')) or k in ['classes.dex','resources.arsc','AndroidManifest.xml'] for k in z.namelist())
    dex=z.read('classes.dex')
    assert b'cn/lumishare/assist/WifiTile' in dex and b'cn/lumishare/direct/' not in dex
    assert b'android.settings.WIFI_ADD_NETWORKS' in dex and b'android.settings.panel.action.WIFI' in dex
print('PASS private inputs, zero requested permissions, protected tile and APK contents')
with tempfile.TemporaryDirectory() as path:
    test=Path(path)/'Check.java'
    test.write_text("""package cn.lumishare.assist;
    public class Check {
      public static void main(String[] args){
        assert !Format.ssid(null) && !Format.ssid("") && !Format.ssid(" ");
        assert !Format.ssid(String.valueOf((char)0));
        assert !Format.key(null);
        for(int n=0;n<75;n++){
          String s=new String(new char[n]).replace((char)0,(char)65);
          assert Format.ssid(s)==(n>=1&&n<=32);
          assert Format.key(s)==(n>=8&&n<=63);
          String multi=s.replace((char)65,(char)0x4e00);
          assert Format.ssid(multi)==(n>=1&&n<=10);
          assert !Format.key(multi);
        }
        for(int c=0;c<160;c++){
          String s=new String(new char[10]).replace((char)0,(char)c);
          assert Format.key(s)==(c>=32&&c<=126);
        }
      }
    }""",encoding='utf8')
    subprocess.run([str(args.jdk/'javac'),'--release','8','-Xlint:-options','-encoding','UTF-8','-d',path,str(src/'Format.java'),str(test)],check=True)
    subprocess.run([str(args.jdk/'java'),'-ea','-cp',path,'cn.lumishare.assist.Check'],check=True)
print('PASS 463 synthetic boundary assertions')

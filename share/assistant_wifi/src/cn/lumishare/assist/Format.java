// SPDX-License-Identifier: GPL-3.0-only
package cn.lumishare.assist;
import java.nio.charset.StandardCharsets;

final class Format {
    static boolean ssid(String name){
        return name!=null && !name.trim().isEmpty() &&
            StandardCharsets.UTF_8.newEncoder().canEncode(name) &&
            name.getBytes(StandardCharsets.UTF_8).length<=32 &&
            name.chars().noneMatch(Character::isISOControl);
    }
    static boolean key(CharSequence pass){
        if(pass==null || pass.length()<8 || pass.length()>63)return false;
        for(int i=0;i<pass.length();++i)if(pass.charAt(i)<32 || pass.charAt(i)>126)return false;
        return true;
    }
}

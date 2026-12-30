/* SPDX-License-Identifier: GPL-3.0-only
 * LumiShare 0.7.3 DC-S5 2.90. Fn2 playback sharing and manual, confirmed JPEG transfer.
 * Read-only DCIM access by explicit action. See NOTICE.md for third-party notices and scope. */
#include "s5_plugin_abi.h"
#include "lyra_ptr.h"
#include "photo_list.h"
#include "peers.h"
#include "playback.h"
#include "osd_dcf.h"
#include "share_wifi.h"
#define ID 0x5248534cu
#define AP_ADDR 0x0136a8c0u /* ap0 192.168.54.1, little endian host */
#define MDNS_ADDR 0xfb0000e0u
#define HAS(m) (net && net->struct_size>=offsetof(S5NetSvc,m)+sizeof(net->m) && net->m)
static const S5TrEntry tr[]={
    TRANSLATION("lshr.prepnet",S5_LANG_ZH,"请等热点就绪后再连接"),
    TRANSLATION("lshr.prepnet",S5_LANG_EN,"Please wait before joining"),
    TRANSLATION("lshr.stable",S5_LANG_ZH,"正在确认热点状态"),
    TRANSLATION("lshr.stable",S5_LANG_EN,"Checking Wi-Fi"),
    TRANSLATION("lshr.apfailed",S5_LANG_ZH,"热点未能启动"),
    TRANSLATION("lshr.apfailed",S5_LANG_EN,"Wi-Fi failed to start"),
    TRANSLATION("lshr.apwait",S5_LANG_ZH,"热点启动超时"),
    TRANSLATION("lshr.apwait",S5_LANG_EN,"Wi-Fi startup timed out"),
    TRANSLATION("lshr.fixnet",S5_LANG_ZH,"检查 Lab 独立热点"),
    TRANSLATION("lshr.fixnet",S5_LANG_EN,"Check Lab Wi-Fi"),
    TRANSLATION("lshr.ready72",S5_LANG_ZH,"热点已就绪"),
    TRANSLATION("lshr.ready72",S5_LANG_EN,"Wi-Fi is ready"),
    TRANSLATION("lshr.join73",S5_LANG_ZH,"首次按 DISP 扫码连接"),
    TRANSLATION("lshr.join73",S5_LANG_EN,"First time? DISP for QR"),
    TRANSLATION("lshr.enablemi",S5_LANG_ZH,"连接后开启小米互传"),
    TRANSLATION("lshr.enablemi",S5_LANG_EN,"Join Wi-Fi and enable Share"),
    TRANSLATION("lshr.nodhcp",S5_LANG_ZH,"获取 IP 失败可按右键"),
    TRANSLATION("lshr.nodhcp",S5_LANG_EN,"Right for IP help"),
    TRANSLATION("lshr.helpip",S5_LANG_ZH,"备用静态 IP"),
    TRANSLATION("lshr.helpip",S5_LANG_EN,"Manual IP"),
    TRANSLATION("lshr.ipnote",S5_LANG_ZH,"仅限一台手机手动设置"),
    TRANSLATION("lshr.ipnote",S5_LANG_EN,"Use on one phone only"),
    TRANSLATION("lshr.ipaddr",S5_LANG_ZH,"地址"),
    TRANSLATION("lshr.ipaddr",S5_LANG_EN,"IP"),
    TRANSLATION("lshr.ipgate",S5_LANG_ZH,"网关"),
    TRANSLATION("lshr.ipgate",S5_LANG_EN,"Gateway"),
    TRANSLATION("lshr.ipmask",S5_LANG_ZH,"前缀长度"),
    TRANSLATION("lshr.ipmask",S5_LANG_EN,"Prefix"),
    TRANSLATION("lshr.ipdone",S5_LANG_ZH,"SET  搜索   Q  返回"),
    TRANSLATION("lshr.ipdone",S5_LANG_EN,"SET  Find    Q  Back"),
    TRANSLATION("lshr.codekey",S5_LANG_ZH,"DISP  连接码   Q  关闭"),
    TRANSLATION("lshr.codekey",S5_LANG_EN,"DISP QR    Q Close"),
    TRANSLATION("lshr.codeinfo",S5_LANG_ZH,"扫码连接 Wi-Fi"),
    TRANSLATION("lshr.codeinfo",S5_LANG_EN,"Join Wi-Fi"),
    TRANSLATION("lshr.hideqr",S5_LANG_ZH,"DISP  收起    仅限本人扫码"),
    TRANSLATION("lshr.hideqr",S5_LANG_EN,"DISP Hide   Keep private"),
    TRANSLATION("lshr.chooseqr",S5_LANG_ZH,"SET 选择  DISP 连接码"),
    TRANSLATION("lshr.chooseqr",S5_LANG_EN,"SET Select   DISP QR"),
    TRANSLATION("lshr.qrfail",S5_LANG_ZH,"请在 Lab 查看热点密码"),
    TRANSLATION("lshr.qrfail",S5_LANG_EN,"See Lab Wi-Fi password"),
    TRANSLATION("lshr.retrydns",S5_LANG_ZH,"正在重试设备发现"),
    TRANSLATION("lshr.retrydns",S5_LANG_EN,"Retrying discovery"),
    TRANSLATION("lshr.still",S5_LANG_ZH,"保持连接，等待手机"),
    TRANSLATION("lshr.still",S5_LANG_EN,"Waiting for phone"),
    TRANSLATION("lshr.pickagain",S5_LANG_ZH,"请重新核对回放编号"),
    TRANSLATION("lshr.pickagain",S5_LANG_EN,"Recheck image number"),
    TRANSLATION("lshr.detected",S5_LANG_ZH,"请核对候选照片"),
    TRANSLATION("lshr.detected",S5_LANG_EN,"Check file"),
    TRANSLATION("lshr.autotip",S5_LANG_ZH,"DISP  改选   SET  发送"),
    TRANSLATION("lshr.autotip",S5_LANG_EN,"DISP Edit  SET Invite"),
    TRANSLATION("lshr.osdmiss",S5_LANG_ZH,"编号未确认，请选文件"),
    TRANSLATION("lshr.osdmiss",S5_LANG_EN,"Verify the file manually"),
    TRANSLATION("lshr.waking",S5_LANG_ZH,"正在启动热点"),
    TRANSLATION("lshr.waking",S5_LANG_EN,"Starting Wi-Fi"),
    TRANSLATION("lshr.near",S5_LANG_ZH,"附近设备"),
    TRANSLATION("lshr.near",S5_LANG_EN,"Nearby"),
    TRANSLATION("lshr.wifi",S5_LANG_ZH,"相机热点"),
    TRANSLATION("lshr.wifi",S5_LANG_EN,"Camera Wi-Fi"),
    TRANSLATION("lshr.linking",S5_LANG_ZH,"连接相机热点后开启互传"),
    TRANSLATION("lshr.linking",S5_LANG_EN,"Join camera Wi-Fi and enable Share"),
    TRANSLATION("lshr.look",S5_LANG_ZH,"正在查找手机"),
    TRANSLATION("lshr.look",S5_LANG_EN,"Finding phones"),
    TRANSLATION("lshr.empty",S5_LANG_ZH,"未发现可接收的手机"),
    TRANSLATION("lshr.empty",S5_LANG_EN,"No receivers found"),
    TRANSLATION("lshr.manual",S5_LANG_ZH,"请先在 LUMIX Lab 开热点"),
    TRANSLATION("lshr.manual",S5_LANG_EN,"Enable Wi-Fi in LUMIX Lab"),
    TRANSLATION("lshr.approve",S5_LANG_ZH,"确认发送"),
    TRANSLATION("lshr.approve",S5_LANG_EN,"Confirm"),
    TRANSLATION("lshr.checkname",S5_LANG_ZH,"请核对回放编号"),
    TRANSLATION("lshr.checkname",S5_LANG_EN,"Check playback number"),
    TRANSLATION("lshr.filelist",S5_LANG_ZH,"选择原片"),
    TRANSLATION("lshr.filelist",S5_LANG_EN,"Pick JPEG"),
    TRANSLATION("lshr.myfile",S5_LANG_ZH,"按回放编号查找"),
    TRANSLATION("lshr.myfile",S5_LANG_EN,"Enter photo number"),
    TRANSLATION("lshr.input",S5_LANG_ZH,"输入照片编号"),
    TRANSLATION("lshr.input",S5_LANG_EN,"Photo number"),
    TRANSLATION("lshr.getlist",S5_LANG_ZH,"读取文件名"),
    TRANSLATION("lshr.getlist",S5_LANG_EN,"Reading names"),
    TRANSLATION("lshr.dup",S5_LANG_ZH,"编号重复，请按文件名选"),
    TRANSLATION("lshr.dup",S5_LANG_EN,"Ambiguous number"),
    TRANSLATION("lshr.notfound",S5_LANG_ZH,"没有匹配的 JPEG"),
    TRANSLATION("lshr.notfound",S5_LANG_EN,"No matching JPEG"),
    TRANSLATION("lshr.match",S5_LANG_ZH,"相同文件名请核对目录"),
    TRANSLATION("lshr.match",S5_LANG_EN,"Check folder and name"),
    TRANSLATION("lshr.noitem",S5_LANG_ZH,"请先选择一张 JPEG"),
    TRANSLATION("lshr.noitem",S5_LANG_EN,"Choose a JPEG first"),
    TRANSLATION("lshr.end",S5_LANG_ZH,"已送达"),
    TRANSLATION("lshr.end",S5_LANG_EN,"Delivered"),
    TRANSLATION("lshr.failed",S5_LANG_ZH,"发送未完成"),
    TRANSLATION("lshr.failed",S5_LANG_EN,"Not sent"),
    TRANSLATION("lshr.fixed",S5_LANG_ZH,"原图包含 EXIF 信息"),
    TRANSLATION("lshr.fixed",S5_LANG_EN,"Includes EXIF"),
    TRANSLATION("lshr.to",S5_LANG_ZH,"接收设备"),
    TRANSLATION("lshr.to",S5_LANG_EN,"Send to"),
    TRANSLATION("lshr.retry",S5_LANG_ZH,"SET  重试     Q  关闭"),
    TRANSLATION("lshr.retry",S5_LANG_EN,"SET Retry   Q Close"),
    TRANSLATION("lshr.next",S5_LANG_ZH,"SET  选择     Q  关闭"),
    TRANSLATION("lshr.next",S5_LANG_EN,"SET Select   Q Close"),
    TRANSLATION("lshr.exit",S5_LANG_ZH,"FN2  关闭"),
    TRANSLATION("lshr.exit",S5_LANG_EN,"FN2 Close"),
    TRANSLATION("lshr.again",S5_LANG_ZH,"SET  重新搜索   Q  关闭"),
    TRANSLATION("lshr.again",S5_LANG_EN,"SET Rescan   Q Close"),
    TRANSLATION("lshr.sconfirm",S5_LANG_ZH,"SET  发送邀请   Q  返回"),
    TRANSLATION("lshr.sconfirm",S5_LANG_EN,"SET Invite   Q Back"),
    TRANSLATION("lshr.tipback",S5_LANG_ZH,"Q  返回"),
    TRANSLATION("lshr.tipback",S5_LANG_EN,"Q Back"),
    TRANSLATION("lshr.tipcard",S5_LANG_ZH,"DISP  换卡   SET  选择"),
    TRANSLATION("lshr.tipcard",S5_LANG_EN,"DISP Card   SET Pick"),
    TRANSLATION("lshr.tipnum",S5_LANG_ZH,"左右移位   上下修改   SET"),
    TRANSLATION("lshr.tipnum",S5_LANG_EN,"L/R Move  U/D Edit  SET"),
    TRANSLATION("lshr.cncl",S5_LANG_ZH,"Q  取消发送"),
    TRANSLATION("lshr.cncl",S5_LANG_EN,"Q Cancel"),
    TRANSLATION("lshr.donekey",S5_LANG_ZH,"SET  完成     Q  关闭"),
    TRANSLATION("lshr.donekey",S5_LANG_EN,"SET Done    Q Close"),
    TRANSLATION("lshr.canceling",S5_LANG_ZH,"正在取消"),
    TRANSLATION("lshr.canceling",S5_LANG_EN,"Canceling"),
    TRANSLATION("lshr.sendnow",S5_LANG_ZH,"正在发送"),
    TRANSLATION("lshr.sendnow",S5_LANG_EN,"Sending"),
    TRANSLATION("lshr.intip",S5_LANG_ZH,"回放单张照片时按 FN2"),
    TRANSLATION("lshr.intip",S5_LANG_EN,"Press Fn2 in playback"),
    TRANSLATION("lshr.shortcut",S5_LANG_ZH,"回放互传"),
    TRANSLATION("lshr.shortcut",S5_LANG_EN,"Playback sharing"),
    TRANSLATION("lshr.offkey",S5_LANG_ZH,"快捷键不可用"),
    TRANSLATION("lshr.offkey",S5_LANG_EN,"Fn2 unavailable"),
    TRANSLATION("lshr.unpicked",S5_LANG_ZH,"选择设备后核对照片"),
    TRANSLATION("lshr.unpicked",S5_LANG_EN,"Choose phone, then JPEG"),
    TRANSLATION("lshr.checkshot",S5_LANG_ZH,"请核对文件名再发送"),
    TRANSLATION("lshr.checkshot",S5_LANG_EN,"Verify the filename"),
    TRANSLATION("lshr.waitingap",S5_LANG_ZH,"正在等待热点就绪"),
    TRANSLATION("lshr.waitingap",S5_LANG_EN,"Waiting for Wi-Fi"),
    TRANSLATION("lshr.cardnum",S5_LANG_ZH,"卡"),
    TRANSLATION("lshr.cardnum",S5_LANG_EN,"Card"),
    TRANSLATION("lshr.stalepeer",S5_LANG_ZH,"设备已变，请重新选择"),
    TRANSLATION("lshr.stalepeer",S5_LANG_EN,"Select device again"),
    TRANSLATION("lshr.tab",S5_LANG_ZH,"互传"),
    TRANSLATION("lshr.tab",S5_LANG_EN,"Share"),
    TRANSLATION("lshr.find",S5_LANG_ZH,"查找手机 0.7.3"),
    TRANSLATION("lshr.find",S5_LANG_EN,"Find phone 0.7.3"),
    TRANSLATION("lshr.plan",S5_LANG_ZH,"通道策略"),
    TRANSLATION("lshr.plan",S5_LANG_EN,"Lane policy"),
    TRANSLATION("lshr.four",S5_LANG_ZH,"四路直连"),
    TRANSLATION("lshr.four",S5_LANG_EN,"Up to four"),
    TRANSLATION("lshr.batch",S5_LANG_ZH,"分批建连"),
    TRANSLATION("lshr.batch",S5_LANG_EN,"Staged opens"),
    TRANSLATION("lshr.single",S5_LANG_ZH,"申请单路"),
    TRANSLATION("lshr.single",S5_LANG_EN,"Ask single"),
    TRANSLATION("lshr.recycle",S5_LANG_ZH,"释放通道失败"),
    TRANSLATION("lshr.recycle",S5_LANG_EN,"Release failed"),
    TRANSLATION("lshr.nowait",S5_LANG_ZH,"邀请未获回复"),
    TRANSLATION("lshr.nowait",S5_LANG_EN,"No reply"),
    TRANSLATION("lshr.noack",S5_LANG_ZH,"邀请未确认"),
    TRANSLATION("lshr.noack",S5_LANG_EN,"No invite ACK"),
    TRANSLATION("lshr.catalog",S5_LANG_ZH,"扫描最近照片"),
    TRANSLATION("lshr.catalog",S5_LANG_EN,"Scan recent JPEGs"),
    TRANSLATION("lshr.pick",S5_LANG_ZH,"选择照片"),
    TRANSLATION("lshr.pick",S5_LANG_EN,"Select photo"),
    TRANSLATION("lshr.sendjpg",S5_LANG_ZH,"发送所选原片"),
    TRANSLATION("lshr.sendjpg",S5_LANG_EN,"Send selected JPEG"),
    TRANSLATION("lshr.drive",S5_LANG_ZH,"照片来源"),
    TRANSLATION("lshr.drive",S5_LANG_EN,"Photo source"),
    TRANSLATION("lshr.carda",S5_LANG_ZH,"卡 1"),
    TRANSLATION("lshr.carda",S5_LANG_EN,"Card 1"),
    TRANSLATION("lshr.cardb",S5_LANG_ZH,"卡 2"),
    TRANSLATION("lshr.cardb",S5_LANG_EN,"Card 2"),
    TRANSLATION("lshr.photoask",S5_LANG_ZH,"发送原片及其 EXIF？"),
    TRANSLATION("lshr.photoask",S5_LANG_EN,"Send original with EXIF?"),
    TRANSLATION("lshr.allowjpg",S5_LANG_ZH,"发送邀请"),
    TRANSLATION("lshr.allowjpg",S5_LANG_EN,"Invite"),
    TRANSLATION("lshr.back",S5_LANG_ZH,"取消"),
    TRANSLATION("lshr.back",S5_LANG_EN,"Cancel"),
    TRANSLATION("lshr.nofs",S5_LANG_ZH,"无读卡服务"),
    TRANSLATION("lshr.nofs",S5_LANG_EN,"No file service"),
    TRANSLATION("lshr.nopick",S5_LANG_ZH,"请先扫描照片"),
    TRANSLATION("lshr.nopick",S5_LANG_EN,"Scan photos first"),
    TRANSLATION("lshr.nodir",S5_LANG_ZH,"无法读取目录"),
    TRANSLATION("lshr.nodir",S5_LANG_EN,"Directory error"),
    TRANSLATION("lshr.emptyjpg",S5_LANG_ZH,"没有可发的 JPEG"),
    TRANSLATION("lshr.emptyjpg",S5_LANG_EN,"No suitable JPEG"),
    TRANSLATION("lshr.listed",S5_LANG_ZH,"已读取照片列表"),
    TRANSLATION("lshr.listed",S5_LANG_EN,"List ready"),
    TRANSLATION("lshr.pick4",S5_LANG_ZH,"请选择四路直连"),
    TRANSLATION("lshr.pick4",S5_LANG_EN,"Choose up to four"),
    TRANSLATION("lshr.moved",S5_LANG_ZH,"原片已变，请重扫"),
    TRANSLATION("lshr.moved",S5_LANG_EN,"File changed"),
    TRANSLATION("lshr.badjpg",S5_LANG_ZH,"JPEG 读取异常"),
    TRANSLATION("lshr.badjpg",S5_LANG_EN,"JPEG read error"),
    TRANSLATION("lshr.sizebad",S5_LANG_ZH,"原片大小已变"),
    TRANSLATION("lshr.sizebad",S5_LANG_EN,"Size changed"),
    TRANSLATION("lshr.fileread",S5_LANG_ZH,"读取照片失败"),
    TRANSLATION("lshr.fileread",S5_LANG_EN,"Read failed"),
    TRANSLATION("lshr.xfer",S5_LANG_ZH,"发送进度"),
    TRANSLATION("lshr.xfer",S5_LANG_EN,"JPEG progress"),
    TRANSLATION("lshr.idlepic",S5_LANG_ZH,"未选择"),
    TRANSLATION("lshr.idlepic",S5_LANG_EN,"None"),
    TRANSLATION("lshr.readyjpg",S5_LANG_ZH,"已选择照片"),
    TRANSLATION("lshr.readyjpg",S5_LANG_EN,"Selection ready"),
    TRANSLATION("lshr.verifyjpg",S5_LANG_ZH,"正在核对照片"),
    TRANSLATION("lshr.verifyjpg",S5_LANG_EN,"Checking file"),
    TRANSLATION("lshr.waiting",S5_LANG_ZH,"等候确认"),
    TRANSLATION("lshr.waiting",S5_LANG_EN,"Confirm on camera"),
    TRANSLATION("lshr.result",S5_LANG_ZH,"当前结果"),
    TRANSLATION("lshr.result",S5_LANG_EN,"Result"),
    TRANSLATION("lshr.reason",S5_LANG_ZH,"返回码 / 通道"),
    TRANSLATION("lshr.reason",S5_LANG_EN,"Code / TCP"),
    TRANSLATION("lshr.nocode",S5_LANG_ZH,"未提供"),
    TRANSLATION("lshr.nocode",S5_LANG_EN,"Not provided"),
    TRANSLATION("lshr.badcode",S5_LANG_ZH,"格式异常"),
    TRANSLATION("lshr.badcode",S5_LANG_EN,"Malformed"),
    TRANSLATION("lshr.link",S5_LANG_ZH,"相机网络"),
    TRANSLATION("lshr.link",S5_LANG_EN,"Network"),
    TRANSLATION("lshr.target",S5_LANG_ZH,"手机 IP 尾号"),
    TRANSLATION("lshr.target",S5_LANG_EN,"Phone IP suffix"),
    TRANSLATION("lshr.count",S5_LANG_ZH,"查询入队 / 回复"),
    TRANSLATION("lshr.count",S5_LANG_EN,"Queued / replies"),
    TRANSLATION("lshr.raw",S5_LANG_ZH,"收包 / 过滤 / 补查"),
    TRANSLATION("lshr.raw",S5_LANG_EN,"Rx / skip / TXT"),
    TRANSLATION("lshr.loop",S5_LANG_ZH,"端口 / 本机回环"),
    TRANSLATION("lshr.loop",S5_LANG_EN,"Port / local echo"),
    TRANSLATION("lshr.idle",S5_LANG_ZH,"待查找"),
    TRANSLATION("lshr.idle",S5_LANG_EN,"Idle"),
    TRANSLATION("lshr.wait",S5_LANG_ZH,"等待网络"),
    TRANSLATION("lshr.wait",S5_LANG_EN,"Waiting"),
    TRANSLATION("lshr.scan",S5_LANG_ZH,"查找中…"),
    TRANSLATION("lshr.scan",S5_LANG_EN,"Searching"),
    TRANSLATION("lshr.found",S5_LANG_ZH,"收到互传公告"),
    TRANSLATION("lshr.found",S5_LANG_EN,"Phone advertised"),
    TRANSLATION("lshr.off",S5_LANG_ZH,"未开放或已离线"),
    TRANSLATION("lshr.off",S5_LANG_EN,"Off or offline"),
    TRANSLATION("lshr.none",S5_LANG_ZH,"未收到回复"),
    TRANSLATION("lshr.none",S5_LANG_EN,"No reply"),
    TRANSLATION("lshr.other",S5_LANG_ZH,"无有效公告"),
    TRANSLATION("lshr.other",S5_LANG_EN,"No match"),
    TRANSLATION("lshr.down",S5_LANG_ZH,"请开独立热点"),
    TRANSLATION("lshr.down",S5_LANG_EN,"Enable Lab AP"),
    TRANSLATION("lshr.linux",S5_LANG_ZH,"Linux 未就绪"),
    TRANSLATION("lshr.linux",S5_LANG_EN,"Linux not ready"),
    TRANSLATION("lshr.daemon",S5_LANG_ZH,"缺少 NET 服务"),
    TRANSLATION("lshr.daemon",S5_LANG_EN,"No daemon"),
    TRANSLATION("lshr.ready",S5_LANG_ZH,"热点就绪"),
    TRANSLATION("lshr.ready",S5_LANG_EN,"AP ready"),
    TRANSLATION("lshr.missing",S5_LANG_ZH,"接口缺失"),
    TRANSLATION("lshr.missing",S5_LANG_EN,"Unavailable"),
    TRANSLATION("lshr.yes",S5_LANG_ZH,"通过"),
    TRANSLATION("lshr.yes",S5_LANG_EN,"OK"),
    TRANSLATION("lshr.no",S5_LANG_ZH,"未回"),
    TRANSLATION("lshr.no",S5_LANG_EN,"Miss"),
    TRANSLATION("lshr.ptr",S5_LANG_ZH,"仅有服务名"),
    TRANSLATION("lshr.ptr",S5_LANG_EN,"PTR only"),
    TRANSLATION("lshr.error",S5_LANG_ZH,"网络读取失败"),
    TRANSLATION("lshr.error",S5_LANG_EN,"Network error"),
    TRANSLATION("lshr.busy",S5_LANG_ZH,"系统忙，重试"),
    TRANSLATION("lshr.busy",S5_LANG_EN,"Busy, retry"),
    TRANSLATION("lshr.fail",S5_LANG_ZH,"UDP 打开失败"),
    TRANSLATION("lshr.fail",S5_LANG_EN,"Open failed"),
    TRANSLATION("lshr.lost",S5_LANG_ZH,"网络中断"),
    TRANSLATION("lshr.lost",S5_LANG_EN,"Link lost"),
    TRANSLATION("lshr.timeout",S5_LANG_ZH,"绑定超时"),
    TRANSLATION("lshr.timeout",S5_LANG_EN,"Bind timeout"),
    TRANSLATION("lshr.drop",S5_LANG_ZH,"查询未入队"),
    TRANSLATION("lshr.drop",S5_LANG_EN,"Queue failed"),
    TRANSLATION("lshr.stop",S5_LANG_ZH,"已取消"),
    TRANSLATION("lshr.stop",S5_LANG_EN,"Cancelled"),
    TRANSLATION("lshr.auto",S5_LANG_ZH,"自动"),
    TRANSLATION("lshr.auto",S5_LANG_EN,"Auto"),
    TRANSLATION("lshr.wrong",S5_LANG_ZH,"需 Lab 独立热点"),
    TRANSLATION("lshr.wrong",S5_LANG_EN,"Lab AP required"),
    TRANSLATION("lshr.clean",S5_LANG_ZH,"关闭异常"),
    TRANSLATION("lshr.clean",S5_LANG_EN,"Close error"),
    TRANSLATION("lshr.invite",S5_LANG_ZH,"邀请接收测试图"),
    TRANSLATION("lshr.invite",S5_LANG_EN,"Invite SAMPLE.JPG"),
    TRANSLATION("lshr.progress",S5_LANG_ZH,"传输阶段"),
    TRANSLATION("lshr.progress",S5_LANG_EN,"Transfer stage"),
    TRANSLATION("lshr.delay",S5_LANG_ZH,"邀请前等待"),
    TRANSLATION("lshr.delay",S5_LANG_EN,"Preflight delay"),
    TRANSLATION("lshr.hold",S5_LANG_ZH,"等待手机就绪"),
    TRANSLATION("lshr.hold",S5_LANG_EN,"Waiting for phone"),
    TRANSLATION("lshr.check",S5_LANG_ZH,"正在复核手机"),
    TRANSLATION("lshr.check",S5_LANG_EN,"Rechecking"),
    TRANSLATION("lshr.first",S5_LANG_ZH,"请先查找手机"),
    TRANSLATION("lshr.first",S5_LANG_EN,"Find phone first"),
    TRANSLATION("lshr.choose",S5_LANG_ZH,"请指定 IP 尾号"),
    TRANSLATION("lshr.choose",S5_LANG_EN,"Choose IP suffix"),
    TRANSLATION("lshr.changed",S5_LANG_ZH,"手机信息已变"),
    TRANSLATION("lshr.changed",S5_LANG_EN,"Target changed"),
    TRANSLATION("lshr.expired",S5_LANG_ZH,"请重新查找"),
    TRANSLATION("lshr.expired",S5_LANG_EN,"Find again"),
    TRANSLATION("lshr.running",S5_LANG_ZH,"传输中"),
    TRANSLATION("lshr.running",S5_LANG_EN,"Active"),
    TRANSLATION("lshr.entropy",S5_LANG_ZH,"随机源未就绪"),
    TRANSLATION("lshr.entropy",S5_LANG_EN,"No system RNG"),
    TRANSLATION("lshr.nomem",S5_LANG_ZH,"内存不足"),
    TRANSLATION("lshr.nomem",S5_LANG_EN,"Out of memory"),
    TRANSLATION("lshr.open",S5_LANG_ZH,"打开会话"),
    TRANSLATION("lshr.open",S5_LANG_EN,"Opening"),
    TRANSLATION("lshr.sync",S5_LANG_ZH,"连接手机"),
    TRANSLATION("lshr.sync",S5_LANG_EN,"Sync"),
    TRANSLATION("lshr.mode",S5_LANG_ZH,"协商互传"),
    TRANSLATION("lshr.mode",S5_LANG_EN,"Negotiating"),
    TRANSLATION("lshr.key",S5_LANG_ZH,"建立加密会话"),
    TRANSLATION("lshr.key",S5_LANG_EN,"Session key"),
    TRANSLATION("lshr.service",S5_LANG_ZH,"请求互传服务"),
    TRANSLATION("lshr.service",S5_LANG_EN,"Service"),
    TRANSLATION("lshr.proxy",S5_LANG_ZH,"建立代理通道"),
    TRANSLATION("lshr.proxy",S5_LANG_EN,"Proxy"),
    TRANSLATION("lshr.hello",S5_LANG_ZH,"读取通道信息"),
    TRANSLATION("lshr.hello",S5_LANG_EN,"Stream info"),
    TRANSLATION("lshr.lanes",S5_LANG_ZH,"连接数据通道"),
    TRANSLATION("lshr.lanes",S5_LANG_EN,"Connecting"),
    TRANSLATION("lshr.queue",S5_LANG_ZH,"提交请求"),
    TRANSLATION("lshr.queue",S5_LANG_EN,"Submitting"),
    TRANSLATION("lshr.waitphone",S5_LANG_ZH,"等待手机接收"),
    TRANSLATION("lshr.waitphone",S5_LANG_EN,"Check phone"),
    TRANSLATION("lshr.accept",S5_LANG_ZH,"手机已同意"),
    TRANSLATION("lshr.accept",S5_LANG_EN,"Accepted"),
    TRANSLATION("lshr.bytes",S5_LANG_ZH,"发送 JPEG"),
    TRANSLATION("lshr.bytes",S5_LANG_EN,"Sending JPEG"),
    TRANSLATION("lshr.confirm",S5_LANG_ZH,"等待完成回执"),
    TRANSLATION("lshr.confirm",S5_LANG_EN,"Final receipt"),
    TRANSLATION("lshr.done",S5_LANG_ZH,"发送完成"),
    TRANSLATION("lshr.done",S5_LANG_EN,"Delivered"),
    TRANSLATION("lshr.deny",S5_LANG_ZH,"手机未同意"),
    TRANSLATION("lshr.deny",S5_LANG_EN,"Not accepted"),
    TRANSLATION("lshr.nack",S5_LANG_ZH,"未确认完成"),
    TRANSLATION("lshr.nack",S5_LANG_EN,"Unconfirmed"),
    TRANSLATION("lshr.auth",S5_LANG_ZH,"加密响应异常"),
    TRANSLATION("lshr.auth",S5_LANG_EN,"Invalid response"),
    TRANSLATION("lshr.endpeer",S5_LANG_ZH,"手机结束会话"),
    TRANSLATION("lshr.endpeer",S5_LANG_EN,"Peer closed"),
    TRANSLATION("lshr.visible",S5_LANG_ZH,"请开所有人可见"),
    TRANSLATION("lshr.visible",S5_LANG_EN,"Enable Everyone"),
    TRANSLATION("lshr.noservice",S5_LANG_ZH,"互传服务拒绝"),
    TRANSLATION("lshr.noservice",S5_LANG_EN,"Service refused"),
    TRANSLATION("lshr.handshake",S5_LANG_ZH,"加密协商异常"),
    TRANSLATION("lshr.handshake",S5_LANG_EN,"Handshake error"),
    TRANSLATION("lshr.protocol",S5_LANG_ZH,"协议响应异常"),
    TRANSLATION("lshr.protocol",S5_LANG_EN,"Protocol error"),
    TRANSLATION("lshr.ctrl",S5_LANG_ZH,"控制通道异常"),
    TRANSLATION("lshr.ctrl",S5_LANG_EN,"Control error"),
    TRANSLATION("lshr.encode",S5_LANG_ZH,"请求生成失败"),
    TRANSLATION("lshr.encode",S5_LANG_EN,"Encoding error"),
    TRANSLATION("lshr.chhead",S5_LANG_ZH,"通道包头异常"),
    TRANSLATION("lshr.chhead",S5_LANG_EN,"Bad header"),
    TRANSLATION("lshr.chrtm",S5_LANG_ZH,"通道消息异常"),
    TRANSLATION("lshr.chrtm",S5_LANG_EN,"Bad RTM"),
    TRANSLATION("lshr.chtlv",S5_LANG_ZH,"通道字段异常"),
    TRANSLATION("lshr.chtlv",S5_LANG_EN,"Bad fields"),
    TRANSLATION("lshr.chport",S5_LANG_ZH,"通道端口无效"),
    TRANSLATION("lshr.chport",S5_LANG_EN,"Invalid port"),
    TRANSLATION("lshr.chkey",S5_LANG_ZH,"通道密钥异常"),
    TRANSLATION("lshr.chkey",S5_LANG_EN,"Key format"),
    TRANSLATION("lshr.chnum",S5_LANG_ZH,"通道数量无效"),
    TRANSLATION("lshr.chnum",S5_LANG_EN,"Invalid count"),
    TRANSLATION("lshr.chlimit",S5_LANG_ZH,"超过四路上限"),
    TRANSLATION("lshr.chlimit",S5_LANG_EN,"Over 4 lanes"),
    TRANSLATION("lshr.chslot",S5_LANG_ZH,"连接未入队"),
    TRANSLATION("lshr.chslot",S5_LANG_EN,"Open failed"),
    TRANSLATION("lshr.chconn",S5_LANG_ZH,"连接未建立"),
    TRANSLATION("lshr.chconn",S5_LANG_EN,"Connect failed"),
    TRANSLATION("lshr.chlost",S5_LANG_ZH,"所需通道断开"),
    TRANSLATION("lshr.chlost",S5_LANG_EN,"Lane closed"),
    TRANSLATION("lshr.chwrite",S5_LANG_ZH,"数据写入失败"),
    TRANSLATION("lshr.chwrite",S5_LANG_EN,"Write failed"),
    TRANSLATION("lshr.chtime",S5_LANG_ZH,"连接超时"),
    TRANSLATION("lshr.chtime",S5_LANG_EN,"Open timeout"),
    TRANSLATION("lshr.chstall",S5_LANG_ZH,"数据写入超时"),
    TRANSLATION("lshr.chstall",S5_LANG_EN,"Write timeout"),
    TRANSLATION("lshr.deadline",S5_LANG_ZH,"操作超时"),
    TRANSLATION("lshr.deadline",S5_LANG_EN,"Timed out"),
};
static const S5FsSvc *photo_fs;
static int32_t photo_drive=1,photo_index=1;
static LsPhoto selected_photo;
static unsigned photo_pending,dialog_serial,dialog_active,dialog_generation;
static volatile unsigned photo_pct,photo_progress;
static int photo_fs_ready(void){
    return photo_fs&&photo_fs->struct_size>=offsetof(S5FsSvc,size64)+sizeof(photo_fs->size64)&&
           photo_fs->open&&photo_fs->read&&photo_fs->close&&photo_fs->size64&&photo_fs->dir_list;
}
static const S5UiSvc *ui;
static const S5NetSvc *net;
static const S5SchedSvc *sched;
static const S5SysSvc *sys;
static const char *volatile result="lshr.idle";
static volatile int32_t sock=-1;
static volatile unsigned generation, pending_cancel, seen_off, sent, replies;
static unsigned start_ms,last_ms,target;
static unsigned watch_armed;
static unsigned fixed,local_port,received,ignored,loop_ok,followed;
static uint8_t ls_ptr_hosts[8];
static unsigned ls_ptr_count;
static uint8_t echo[12];
/* Keep the local error and optional numeric return code, never packets. */
static unsigned resolving;
static uint32_t first_reply;
#define LS_SETTLE_MS 250u
/* The PC flow permits the receiver to settle before it opens a session.
 * Delay the directed recheck itself, not a service request after a refusal.
 * Require a fresh matching response, and never retry a refused service. */
#define LS_PREFLIGHT_MS (5000u-LS_SETTLE_MS)
static int32_t wait_for_phone=1;
static int32_t lane_mode; /* 0 capped, 1 staged, 2 request single. Session-local. */
static volatile unsigned hs_error,lane_stat;
static volatile int lane_rc;
static void clear_stats(void){
    photo_progress=photo_pct=0;
    hs_error=resolving=lane_stat=0;lane_rc=0;
    sent=replies=seen_off=pending_cancel=0;
    local_port=received=ignored=loop_ok=followed=ls_ptr_count=0;
}
static int32_t suffix=2; /* 1 = automatic. Lab DHCP 2..30; 31 reserved for one manual phone. */
static int udp_ok(void){return HAS(udp_open)&&HAS(udp_close)&&HAS(udp_sendto)&&HAS(udp_get_port);}
static const char *problem(void){
    if(!HAS(get_status))return "lshr.missing";
    S5NetStatus st;
    int v=net->get_status(&st);
    if(v==S5_NET_ERR_NO_DAEMON)return "lshr.daemon";
    if(v!=S5_NET_OK)return "lshr.error";
    if(!st.enabled)return "lshr.down";
    if(!st.linux_ready)return "lshr.linux";
    if(!st.wifi_up||!st.ipv4_be)return "lshr.down";
    if(st.ipv4_be!=AP_ADDR||st.if_name[0]!='a'||st.if_name[1]!='p'||st.if_name[2]!='0'||st.if_name[3])return "lshr.wrong";
    return 0;
}
/* A playback HUD and the settings page never borrow each other's consent. */
static const S5KeySvc *ls_keys;
static const void *(*ls_query)(uint32_t,uint32_t);
static LsPeers ls_nearby;
static volatile unsigned ls_panel,ls_collecting,ls_wants_exit,ls_dirty;
static int ls_key_ready;
static unsigned ls_auto_file,ls_osd_folder,ls_osd_image;
static int ls_frame_current(void);
static int ls_play_screen(void){
    S5ScreenState sc={0};
    return ls_keys&&ls_keys->get_screen_state(&sc)==S5_KEY_SCOPE_PLAYBACK&&
           sc.screen_id==0x3001&&!ui->is_open();
}
static int ls_foreground(void){
    return ls_panel?(!ls_wants_exit&&ls_play_screen()):ui->is_open();
}
static void redraw(void){
    if(ls_panel)ls_dirty=1;
    else if(ui->is_open())ui->invalidate();
}
static void finish(const char *msg,int close_it);
#include "transfer.h"
static void finish(const char *msg,int close_it){
    photo_pending=0;
    int id=sock;
    sock=-1;
    if(verify_peer){chosen_ip=0;verify_peer=0;}
    if(close_it&&id>=0&&net->udp_close(id)!=S5_NET_OK)msg="lshr.clean";
    result=msg;redraw();
}
/* Only close in our own UDP event: slot numbers can be recycled after
 * the radio is switched off. The independent watchdog never closes by ID. */
static void watchdog(void *ctx){
    (void)ctx;
    watch_armed=0;
    if(sock<0)return;
    uint32_t age=sys->tick_ms()-(transfer_active?alive_ms:start_ms);
    /* A rapid retry reuses the existing alarm. Only one queued job. */
    if(age<11000){
        if(sched->post_deferred(11000-age,S5_SCHED_PRIO_LOW,watchdog,0)==0){
            watch_armed=1;
            return;
        }
        if(transfer_active)ls_release(0);
        finish("lshr.busy",0);
        return;
    }
    if(transfer_active)ls_release(0);
    finish("lshr.lost",0);
}
static void event(void *,int32_t,uint32_t,uint32_t,uint16_t,const uint8_t *,uint32_t);
static int open_port(unsigned use_fixed){
    ++generation;
    fixed=use_fixed;
    sock=net->udp_open(fixed?5353:0,0,event,(void*)(uintptr_t)generation);
    return sock>=0;
}
/* The SDK pre-fills the requested fixed port before the Linux ACK. A unique
 * self-datagram exercises the real bridge without counting it as a phone. */
static void local_test(int32_t id){
    echo[0]='L';echo[1]='S';echo[2]='0';echo[3]='3';
    for(unsigned i=0;i<4;i++){
        echo[4+i]=(uint8_t)(generation>>(8*i));
        echo[8+i]=(uint8_t)(start_ms>>(8*i));
    }
    (void)net->udp_sendto(id,AP_ADDR,(uint16_t)local_port,echo,sizeof(echo));
}
static void incoming(int32_t id,uint32_t ip,uint16_t port,const uint8_t *data,uint32_t len){
    if(ip==AP_ADDR){
        if(data&&local_port&&port==local_port&&len==sizeof(echo)){
            for(unsigned i=0;i<len;i++)if(echo[i]!=data[i])return;
            loop_ok=1;
        }
        return;
    }
    if(received<999)received++;
    if(!sent||port!=5353||!data||len<12||len>S5_NET_MAX_UDP_PAYLOAD||!(data[2]&128)||
       (ip&0xffffffu)!=(AP_ADDR&0xffffffu)||(ip>>24)<2||(ip>>24)==255||
       (target>1&&(ip>>24)!=target)){
        if(ignored<999)ignored++;
        return;
    }
    if(replies<999)replies++;
    if(ls_collecting&&!verify_peer){
        unsigned before=ls_nearby.count;
        int kind=ls_peers_update(&ls_nearby,ip,data,len,sys->tick_ms());
        if(kind||before!=ls_nearby.count)ls_dirty=1;
        if(kind==1)seen_off=1;
        if(kind)return;
    }
    LyraEndpoint ep;
    int status=verify_peer?lyra_records_ex(data,len,&ep,&chosen):lyra_endpoint(data,len,&ep);
    if(ls_collecting&&!verify_peer&&status==2)return;
    if(status==2){
        if(verify_peer){
            if(chosen_ip!=ip||chosen.instance!=ep.instance||chosen.port!=ep.port||
               chosen.medium!=ep.medium||sys->tick_ms()-chosen_ms>60000){
                chosen_ip=0;finish("lshr.changed",1);return;
            }
            /* Accept explicit withdrawals, address/port changes and user
             * cancellation before opening a new connection. Duplicates do
             * not restart this short window. No extra queries or retries. */
            if(!resolving){first_reply=sys->tick_ms();resolving=1;}
        }else{
            if(target>1){
                chosen_ip=ip;chosen_ms=sys->tick_ms();
                chosen.instance=ep.instance;chosen.port=ep.port;chosen.medium=ep.medium;
            }
            finish("lshr.found",1);
        }
        return;
    }
    if(status==1){
        if(verify_peer){chosen_ip=0;finish("lshr.off",1);return;}
        seen_off=1;return;
    }
    /* A bare PTR is not evidence that sharing is enabled. Query only the
     * exact instance and sender, at most once, never a supplied destination. */
    int collecting=ls_collecting&&!verify_peer;
    if((collecting?ls_ptr_count<sizeof(ls_ptr_hosts):!followed)&&sys->tick_ms()-start_ms<8700&&!problem()){
        uint8_t host=(uint8_t)(ip>>24);
        if(collecting)for(unsigned i=0;i<ls_ptr_count;i++)if(ls_ptr_hosts[i]==host)return;
        uint8_t txt[48];
        unsigned n=lyra_txt_query(data,len,txt,sizeof(txt));
        if(n){
            if(!fixed){txt[0]=0x11;txt[1]=0xa0;txt[n-2]=0;}
            if(collecting)ls_ptr_hosts[ls_ptr_count++]=host;
            if(net->udp_sendto(id,ip,5353,txt,n)==(int)n)followed=1;
            else if(!followed)followed=2;
        }
    }
}
static void event(void *ctx,int32_t id,uint32_t ev,uint32_t ip,uint16_t port,const uint8_t *data,uint32_t len){
    if(ev==S5_NET_EV_TICK&&((uintptr_t)ctx!=generation||sock!=id)){
        if(id!=sock&&id>=0)net->udp_close(id);
        return;
    }
    if((uintptr_t)ctx!=generation||id<0||id!=sock)return;
    if(ev==S5_NET_EV_CLOSED){
        /* Linux refused the bind and SDK already released this slot. */
        sock=-1;
        if(pending_cancel||!ls_foreground()){finish("lshr.stop",0);return;}
        if(fixed&&!loop_ok&&!replies&&sys->tick_ms()-start_ms<2000&&!problem()){
            clear_stats();
            if(open_port(0)){result="lshr.wait";return;}
        }
        finish("lshr.fail",0);return;
    }
    if(pending_cancel||!ls_foreground()){finish("lshr.stop",1);return;}
    if(ev!=S5_NET_EV_TICK&&ev!=S5_NET_EV_UDP_RECV)return;
    uint32_t now=sys->tick_ms(),elapsed=now-start_ms;
    if(elapsed>=9000){
        if(ls_collecting&&ls_nearby.count)finish("lshr.found",1);
        else if(!sent)finish("lshr.timeout",1);
        else if(!replies)finish("lshr.none",1);
        else finish(seen_off?"lshr.off":followed==1?"lshr.ptr":followed==2?"lshr.drop":"lshr.other",1);
        return;
    }
    if(ev==S5_NET_EV_UDP_RECV){incoming(id,ip,port,data,len);return;}
    if(!local_port)local_port=net->udp_get_port(id);
    if(!local_port){
        if(elapsed>=2000)finish("lshr.timeout",1);
        return;
    }
    if(verify_peer&&!sent){
        if(wait_for_phone&&elapsed<LS_PREFLIGHT_MS)return;
        stage_name="lshr.check";
    }
    if(verify_peer&&resolving){
        if(now-first_reply<LS_SETTLE_MS)return;
        if(!chosen_ip||now-chosen_ms>=60000){finish("lshr.expired",1);return;}
        resolving=0;
        ls_begin();return;
    }
    if(sent>=3||(sent&&now-last_ms<3000))return;
    if(problem()){finish("lshr.lost",1);return;}
    if(!sent)local_test(id);
    /* First ask for a unicast reply from the new socket, then use normal
     * mDNS questions. On a bind conflict use the legacy format only. */
    static uint8_t request[]="\0\0\0\0\0\1\0\0\0\0\0\0"
        "\012_lyra-mdns\004_udp\005local\0\0\014\0\1";
    request[0]=fixed?0:0x11;request[1]=fixed?0:0x9f;
    request[sizeof(request)-3]=(fixed&&!sent)?0x80:0;
    uint32_t dest=target>1?((AP_ADDR&0xffffffu)|(target<<24)):MDNS_ADDR;
    if(net->udp_sendto(id,dest,5353,request,sizeof(request)-1)!=(int)sizeof(request)-1){
        finish("lshr.drop",1);return;
    }
    /* ap0 can lose multicast. Also ask the last known DHCP endpoint for
     * this service only. Never take this address as proof of identity. */
    if(ls_collecting&&suffix>=2&&suffix<=31){
        uint32_t known=(AP_ADDR&0xffffffu)|((uint32_t)suffix<<24);
        (void)net->udp_sendto(id,known,5353,request,sizeof(request)-1);
    }
    sent++;last_ms=now;result="lshr.scan";
}
static void search(unsigned verifying){
    if(sock>=0){pending_cancel=1;return;}
    clear_stats();
    last_reason=(LsReason){0,0};
    verify_peer=verifying;
    if(!verifying)chosen_ip=0;
    stage_name=verifying?(wait_for_phone?"lshr.hold":"lshr.check"):"lshr.idle";
    const char *msg=problem();
    if(msg){finish(msg,0);return;}
    if(!udp_ok()||!sched||!sys||
       sched->struct_size<offsetof(S5SchedSvc,post_deferred)+sizeof(sched->post_deferred)||
       sys->struct_size<offsetof(S5SysSvc,tick_ms)+sizeof(sys->tick_ms)||
       !sched->post_deferred||!sys->tick_ms){finish("lshr.missing",0);return;}
    target=ls_collecting?1u:(unsigned)suffix;
    start_ms=sys->tick_ms();
    if(!watch_armed){
        if(sched->post_deferred(11000,S5_SCHED_PRIO_LOW,watchdog,0)!=0){finish("lshr.busy",0);return;}
        watch_armed=1;
    }
    result=verifying&&wait_for_phone?"lshr.hold":"lshr.wait";
    if(!open_port(1)&&!open_port(0)){finish("lshr.fail",0);return;}
    redraw();
}
/* The SDK can silently discard a modal on menu teardown. A new menu
 * command invalidates the old token, never implicitly confirming it. */
static void dismiss_pending_dialog(void){
    if(dialog_active){dialog_active=0;result="lshr.stop";}
}
static void find(void *ctx){(void)ctx;if(ls_panel)return;dismiss_pending_dialog();photo_pending=0;search(0);}
static void invite(void *ctx){
    if(ls_panel)return;
    (void)ctx;
    dismiss_pending_dialog();
    photo_pending=0;
    if(sock>=0){pending_cancel=1;return;}
    hs_error=lane_stat=0;lane_rc=0;
    if(suffix==1){finish("lshr.choose",0);return;}
    if(!chosen_ip||chosen_ip>>24!=(unsigned)suffix){finish("lshr.first",0);return;}
    if(sys->tick_ms()-chosen_ms>=50000){chosen_ip=0;finish("lshr.expired",0);return;}
    search(1);
}
static int32_t get_plan(void *ctx){(void)ctx;return lane_mode;}
static void set_plan(void *ctx,int32_t v){if(ls_panel)return;
    (void)ctx;
    if(sock<0&&v>=0&&v<=2&&v!=lane_mode){
        dismiss_pending_dialog();
        lane_mode=v;chosen_ip=0;clear_stats();
        result=stage_name="lshr.idle";
    }
}
static int32_t get_wait(void *ctx){(void)ctx;return wait_for_phone;}
static void set_wait(void *ctx,int32_t v){if(ls_panel)return;
    (void)ctx;
    if(sock<0&&(v==0||v==1)&&v!=wait_for_phone){dismiss_pending_dialog();wait_for_phone=v;}
}
static int32_t get(void *ctx){(void)ctx;return suffix;}
static void set(void *ctx,int32_t v){if(ls_panel)return;(void)ctx;if(sock<0&&v>=1&&v<=31&&v!=suffix){dismiss_pending_dialog();suffix=v;chosen_ip=0;stage_name="lshr.idle";result="lshr.idle";clear_stats();}}
static char *digits(char *p,unsigned v){
    if(v>=10000)*p++='0'+v/10000;
    if(v>=1000)*p++='0'+(v/1000)%10;
    if(v>=100)*p++='0'+(v/100)%10;
    if(v>=10)*p++='0'+(v/10)%10;
    *p++='0'+v%10;*p=0;return p;
}
/* Metadata is collected only by the scan action. A dialog freezes one path,
 * its size/time and the selected endpoint. No foreground confirmation is
 * reusable, and no card path ever goes into an invitation. */
static void photo_status(const char *key){
    hs_error=lane_stat=0;lane_rc=0;
    photo_progress=photo_pct=0;
    result=key;stage_name="lshr.idle";redraw();
}
static void catalog(void *ctx){
    if(ls_panel)return;
    (void)ctx;
    if(sock>=0)return;
    dismiss_pending_dialog();
    photo_index=1;ls_photo_count=0;
    if(!photo_fs_ready()){photo_status("lshr.nofs");return;}
    int rc=ls_photo_scan(photo_fs,photo_drive==1?'A':'B');
    photo_status(rc<0?"lshr.nodir":ls_photo_count?"lshr.listed":"lshr.emptyjpg");
}
static int32_t photo_get(void *ctx){return (uintptr_t)ctx==16?photo_drive:photo_index;}
static void photo_set(void *ctx,int32_t v){if(ls_panel)return;
    if(sock>=0)return;
    dismiss_pending_dialog();
    if((uintptr_t)ctx==16){
        if((v==1||v==2)&&v!=photo_drive){
            photo_drive=v;photo_index=1;ls_photo_count=0;
            photo_status("lshr.nopick");
        }
        return;
    }
    if(v>=1&&(unsigned)v<=ls_photo_count&&v!=photo_index){
        photo_index=v;photo_status("lshr.readyjpg");
    }
}
static void photo_confirm(void *ctx,int32_t btn){
    if(ls_panel||!dialog_active||(uintptr_t)ctx!=dialog_active)return;
    dialog_active=0;
    if(sock>=0)return;
    if(btn!=1||!ui->is_open()){photo_status("lshr.stop");return;}
    if(generation!=dialog_generation||suffix<=1||!chosen_ip||
       (chosen_ip>>24)!=(unsigned)suffix||sys->tick_ms()-chosen_ms>=50000u){
        chosen_ip=0;photo_status("lshr.expired");return;
    }
    /* Reject an edited or replaced selection without falling back to another
     * photo. The pending copy stays immutable through discovery + approval. */
    if(ls_photo_scan(photo_fs,selected_photo.path[0])<0){photo_status("lshr.nodir");return;}
    for(unsigned i=0;i<ls_photo_count;i++){
        const LsPhoto *p=ls_photos+i;
        if(!lspl_cmp(p->path,selected_photo.path)&&p->size==selected_photo.size&&
            p->date==selected_photo.date&&p->time==selected_photo.time){
            photo_index=(int32_t)i+1;
            photo_pending=1;search(1);return;
        }
    }
    photo_index=1;ls_photo_count=0;photo_status("lshr.moved");
}
static void photo_send(void *ctx){
    if(ls_panel)return;
    (void)ctx;
    dismiss_pending_dialog();
    if(sock>=0){pending_cancel=1;return;}
    photo_pending=0;
    if(photo_index<1||(unsigned)photo_index>ls_photo_count){photo_status("lshr.nopick");return;}
    if(!photo_fs_ready()||!ui->show_dialog){photo_status("lshr.nofs");return;}
    if(lane_mode!=0){photo_status("lshr.pick4");return;}
    if(suffix<=1){photo_status("lshr.choose");return;}
    if(!chosen_ip||(chosen_ip>>24)!=(unsigned)suffix){photo_status("lshr.first");return;}
    if(sys->tick_ms()-chosen_ms>=50000u){chosen_ip=0;photo_status("lshr.expired");return;}
    memcpy(&selected_photo,&ls_photos[photo_index-1],sizeof(selected_photo));
    static char message[88];
    char *p=message;
    *p++=selected_photo.path[0];*p++='/';
    memcpy(p,selected_photo.dir,8);p+=8;*p++='/';
    memcpy(p,selected_photo.name,12);p+=12;*p++='\n';
    p=digits(p,(selected_photo.size+1023u)/1024u);
    static const char label[]=" KiB\n192.168.54.";
    memcpy(p,label,sizeof(label)-1);p+=sizeof(label)-1;
    digits(p,(unsigned)suffix);
    if(!++dialog_serial)++dialog_serial;
    dialog_active=dialog_serial;dialog_generation=generation;
    S5UiDialogSpec dlg={.title="lshr.photoask",.message=message,.btn_left="lshr.back",
                        .btn_right="lshr.allowjpg",.default_btn=0,
                        .ctx=(void*)(uintptr_t)dialog_active,.on_result=photo_confirm};
    photo_status("lshr.waiting");
    if(ui->show_dialog(&dlg)<0){dialog_active=0;photo_status("lshr.busy");}
}
static void format_signed(char out[16],uint32_t value){
    char rev[10];unsigned i=0;
    if(value&0x80000000u){*out++='-';value=0u-value;}
    do{rev[i++]=(char)('0'+value%10);value/=10;}while(value);
    while(i)*out++=rev[--i];
    *out=0;
}
static void format(void *ctx,char *dst,uint32_t cap){
    if(!cap||!dst)return;
    const char *key=0;char tmp[32];
    switch((uintptr_t)ctx){
    case 14:
        if(photo_index<1||(unsigned)photo_index>ls_photo_count)key="lshr.idlepic";
        else{
            char *p=digits(tmp,(unsigned)photo_index);
            *p++='/';p=digits(p,ls_photo_count);*p++=' ';
            memcpy(p,ls_photos[photo_index-1].name,13);
        }
        break;
    case 16:key=photo_drive==1?"lshr.carda":"lshr.cardb";break;
    case 17:
        if(!photo_progress){tmp[0]=tmp[1]='-';tmp[2]=0;}
        else{char *p=digits(tmp,photo_pct);*p++='%';*p=0;}
        break;
    case 12:key=lane_mode==1?"lshr.batch":lane_mode==2?"lshr.single":"lshr.four";break;
    case 11:
        if(wait_for_phone)memcpy(tmp,"5 s",4);
        else memcpy(tmp,"0.25 s",7);
        break;
    case 10:
        if((hs_error>=60&&hs_error<=75)||lane_stat){
            unsigned bits=lane_stat;
            char *p=tmp;
            for(unsigned i=0;i<4;i++){
                if(i)*p++='/';
                *p++=(char)('0'+((bits>>(4*i))&15u));
            }
            int rc=lane_rc;
            if(rc){
                *p++=' ';
                if(rc>=-9999&&rc<=9999){
                    if(rc<0){*p++='-';rc=-rc;}
                    p=digits(p,(unsigned)rc);
                }else *p++='?';
            }
            *p=0;
        }
        else if(hs_error!=27&&hs_error!=42){tmp[0]=tmp[1]='-';tmp[2]=0;}
        else if(last_reason.state==LS_REASON_CODE)format_signed(tmp,last_reason.value);
        else key=last_reason.state==LS_REASON_BAD?"lshr.badcode":"lshr.nocode";
        break;
    case 18:key=ls_key_ready?"lshr.intip":"lshr.offkey";break;
    case 9:key=stage_name;break;
    case 2:key=result;break;
    case 3:key=problem();if(!key)key="lshr.ready";break;
    case 4:if(suffix==1)key="lshr.auto";else{tmp[0]='.';digits(tmp+1,suffix);}break;
    case 5:{char *p=digits(tmp,sent);*p++='/';digits(p,replies);break;}
    case 6:{
        if(!local_port){tmp[0]=tmp[1]='-';tmp[2]=0;break;}
        char *p=digits(tmp,local_port);*p++='/';
        const char *q=S5_UI_TR(ui,loop_ok?"lshr.yes":"lshr.no");
        while(q&&*q&&p<tmp+sizeof(tmp)-1)*p++=*q++;
        *p=0;break;
    }
    default:{
        char *p=digits(tmp,received);*p++='/';
        p=digits(p,ignored);*p++='/';digits(p,followed==1);break;
    }
    }
    const char *s=key?S5_UI_TR(ui,key):tmp;
    unsigned n=0,code=hs_error;
    if((uintptr_t)ctx==2&&code>=10&&code<=99&&cap>=5){
        dst[n++]='H';dst[n++]=(char)('0'+code/10);dst[n++]=(char)('0'+code%10);dst[n++]=' ';
    }
    if(s){
        unsigned j=0;
        while(s[j]&&n+j+1<cap){dst[n+j]=s[j];j++;}
        while(j&&((unsigned char)s[j]&192)==128)j--;
        n+=j;
    }
    dst[n]=0;
}
#define INFO(i,k) {.plugin_fourcc=ID,.item_id=i,.kind=S5_UI_INFO,.label=k,.ctx=(void*)(uintptr_t)i, \
                   .format_val=format,.flags=S5_UI_FLAG_LIVE,.refresh_ms=500}
#include "share_panel.h"
static int start(const S5PluginCtx *c){
    if(!c||c->abi_major!=S5_PLUGIN_ABI_MAJOR||!c->query_service)return -1;
    ui=c->query_service(S5_SVC_UI,1);
    if(!ui||ui->struct_size<sizeof(*ui)||!ui->register_item||!ui->add_l1_tab||
        !ui->register_translations||!ui->tr||!ui->is_open||!ui->invalidate)return -2;
    if(S5_UI_REG_TR(ui,tr)<0)return -3;
    photo_fs=c->query_service(S5_SVC_FS,1);
    net=c->query_service(S5_SVC_NET,1);
    sched=c->query_service(S5_SVC_SCHED,1);
    sys=c->query_service(S5_SVC_SYS,1);
    ls_heap=c->query_service(S5_SVC_HEAP,1);
    ls_query=c->query_service;
    ls_keys=ls_query(S5_SVC_KEY,1);
    static const S5UiItemSpec items[]={
        INFO(18,"lshr.shortcut"),
        {.plugin_fourcc=ID,.item_id=16,.kind=S5_UI_INT,.label="lshr.drive",.ctx=(void*)16,
         .int_min=1,.int_max=2,.int_step=1,.int_fast_step=1,.get_val=photo_get,.set_val=photo_set,.format_val=format},
        {.plugin_fourcc=ID,.item_id=13,.kind=S5_UI_ACTION,.label="lshr.catalog",.on_action=catalog},
        {.plugin_fourcc=ID,.item_id=14,.kind=S5_UI_INT,.label="lshr.pick",.ctx=(void*)14,
         .int_min=1,.int_max=LSPL_FILES,.int_step=1,.int_fast_step=1,.get_val=photo_get,.set_val=photo_set,.format_val=format},
        {.plugin_fourcc=ID,.item_id=4,.kind=S5_UI_INT,.label="lshr.target",.ctx=(void*)4,
         .int_min=1,.int_max=31,.int_step=1,.int_fast_step=1,.get_val=get,.set_val=set,.format_val=format},
        {.plugin_fourcc=ID,.item_id=1,.kind=S5_UI_ACTION,.label="lshr.find",.on_action=find},
        {.plugin_fourcc=ID,.item_id=15,.kind=S5_UI_ACTION,.label="lshr.sendjpg",.on_action=photo_send},
        INFO(2,"lshr.result"),INFO(17,"lshr.xfer"),INFO(9,"lshr.progress"),INFO(10,"lshr.reason"),
        {.plugin_fourcc=ID,.item_id=8,.kind=S5_UI_ACTION,.label="lshr.invite",.on_action=invite},
        {.plugin_fourcc=ID,.item_id=12,.kind=S5_UI_INT,.label="lshr.plan",.ctx=(void*)12,
         .int_min=0,.int_max=2,.int_step=1,.int_fast_step=1,.get_val=get_plan,.set_val=set_plan,.format_val=format},
        INFO(3,"lshr.link"),
        {.plugin_fourcc=ID,.item_id=11,.kind=S5_UI_INT,.label="lshr.delay",.ctx=(void*)11,
         .int_min=0,.int_max=1,.int_step=1,.int_fast_step=1,.get_val=get_wait,.set_val=set_wait,.format_val=format},
        INFO(5,"lshr.count"),INFO(6,"lshr.loop"),INFO(7,"lshr.raw")
    };
    S5UiHandle tab=ui->add_l1_tab("lshr.tab",ID);
    if(tab<0)return -4;
    for(unsigned i=0;i<sizeof(items)/sizeof(*items);i++)if(ui->register_item(tab,items+i)<0)return -5;
    ls_panel_install();
    return 0;
}
static void ls_native_deinit(const S5PluginCtx *ctx,s5_deinit_reason_t reason){
    if(reason==S5_DEINIT_UNLOAD)ls_qr_hide();
    ls_deinit(ctx,reason);
}
static const S5PluginDesc desc={.magic=S5_PLUGIN_DESC_MAGIC,.abi_major=S5_PLUGIN_ABI_MAJOR,.name="lumishr",.on_register=start,.on_deinit=ls_native_deinit};
__attribute__((section(".text.s5_plugin_entry")))
const S5PluginDesc *s5_plugin_entry(void){return &desc;}

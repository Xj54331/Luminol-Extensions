from pathlib import Path as P
import sys,os,textwrap,subprocess
d=P(__file__).resolve().parent
src=P('sdk/src/s5_ui_mgr.c').read_text(encoding='utf8')
def add(at,body):
 global src
 assert src.count(at)==1,at
 src=src.replace(at,body+'\n'+at)
add('uint32_t s5_ui_collect_visible_items(', (d/'decl.h').read_text(encoding='utf-8-sig'))
add('    uint32_t icap = ui_load_items(&items);\n    for (uint32_t i = 0u; i < icap && n < max_ids;', '    if(mm_home>0 && (page==mm_home || page==mm_edit)) return mm_list(page,out_ids,max_ids);')
add('    /* 1. Plugin-registered', '''    if(mm_home>0 && n<max_ids){
        for(unsigned j=0;j<mm_count && n<max_ids;j++){
            MyEntry *e=&mm_entries[mm_order[j]];
            if(!mm_valid(e) || e->enabled!=1) continue;
            if(out_ids) out_ids[n]=e->pg;
            n++;
        }
    }''')
add('        if (pages[p].plugin_fourcc == S5_UI_FOURCC_SYS)','''        if(mm_home>0) {
            unsigned j=0;
            for(;j<mm_count;j++) if(mm_entries[j].pg==(S5UiHandle)p && mm_valid(&mm_entries[j])) break;
            if(j<mm_count) continue;
        }''')
add('        if (pages[p].plugin_fourcc != S5_UI_FOURCC_SYS)','        if((S5UiHandle)p==mm_home) continue;')
add('    /* 3. Built-in system L1 tabs', '    if(mm_home>0 && n<max_ids){if(out_ids)out_ids[n]=mm_home;n++;}')
add('            static const S5UiItemSpec sys_save =', '            mm_place_hud(l2_cfg);')
add('/* ========================= VALUE FORMATTING',(d/'menu.h').read_text(encoding='utf-8-sig'))
add('    (void)s5_ui_cfg_load();\n    ui_sync_active_content_page(1);','    mm_init();')
add('    ui_release_heap_tables();\n    s5_log_register_ui_cb', '    mm_home=mm_edit=mm_button=-1;mm_count=0;')
src=src.replace('    if (key == S5_UI_KEY_UP && count > 0u) {','''    if (top->page==mm_edit && count && (key==S5_UI_KEY_DIAL_L || key==S5_UI_KEY_DIAL_R)) {
        mm_move(top->cursor,key==S5_UI_KEY_DIAL_L?-1:1);
    } else if (key == S5_UI_KEY_UP && count > 0u) {''')
start=src.index('    S5UiPageSlot *pages = 0;',src.index('static int ui_l1_lookup('))
end=src.index('    if (out_handle)',start)
assert end<src.index('static int ui_l2_lookup(',start)
src=src[:start]+'''    S5UiHandle ids[S5_UI_MAX_PAGES];
    n=ui_collect_l1_tabs(ids,S5_UI_MAX_PAGES);
    if (want_idx<n) at_want=ids[want_idx];
    for(uint32_t i=0;i<n;i++) {
        if(ids[i]==target_l1){found=1; if(out_idx)*out_idx=i;break;}
    }
'''+src[end:]
(d/'s5_ui_mgr.c').write_text(src,encoding='utf8')
sys.path.insert(0,'tools')
import build_devkit as b,types
s=P('tools/build_devkit.py').read_text(encoding='utf8').replace('DEVKIT_ROOT / "sdk" / "src" / "s5_ui_mgr.c"','d / "s5_ui_mgr.c"')
g=vars(b).copy()
g.update(args=types.SimpleNamespace(arm_bin=None),build_dir=d,d=d,gen_dir=P('sdk/include/generated').resolve(),out_mod=d/'S5_DK.BIN')
if 'host' in sys.argv:
 exec(textwrap.dedent(s[s.index('    host_test_srcs ='):s.index('    host_exe =')]),g)
 t=P('tests/host_mock_test.c').read_text(encoding='utf8')
 if (d/'test.inc').exists():t=t.replace('int main(void) {',(d/'test.inc').read_text(encoding='utf-8-sig')+'\nint main(void) {\n    setbuf(stdout,NULL);my_test();')
 # Additional My Menu rail before Settings in this fork.
 marker='    assert(s5_ui_handle_key(S5_UI_KEY_DOWN) == 1);  /* L1 -> Settings'
 t=t.replace(marker,'    assert(s5_ui_handle_key(S5_UI_KEY_DOWN) == 1); /* My Menu */\n'+marker)
 (d/'test.c').write_text(t,encoding='utf8')
 subprocess.run([os.environ.get('ZIG','zig'),'cc','-O1','-UNDEBUG','-target','x86-windows-gnu','-DS5_HOST_TEST','-Itests','-Isdk/src',*g['host_includes'],*g['host_test_srcs'][:-1],d/'test.c','-o',d/'host.exe'],check=True,cwd=P.cwd())
 subprocess.run([d/'host.exe'],cwd=d,check=True)
else:
 exec(textwrap.dedent(s[s.index('        gcc = resolve_arm_tool(args.arm_bin, "arm-none-eabi-gcc")',s.index('3] ARMv7 Core')):s.index('        # 3B:')]),g)

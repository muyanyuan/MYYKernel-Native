from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as td:
    p=Path(td); base=p/'components/esp_wifi'
    (base/'esp32s31').mkdir(parents=True)
    (base/'include/esp_private').mkdir(parents=True)
    (base/'esp32s31/esp_adapter.c').write_text('wifi_osi_funcs_t g_wifi_osi_funcs = {\n ._version = ESP_WIFI_OS_ADAPTER_VERSION,\n ._semphr_take = fixture_take,\n};\n')
    (base/'include/esp_private/wifi_os_adapter.h').write_text('#define ESP_WIFI_OS_ADAPTER_VERSION 0x00000009\n')
    arc=base/'lib/esp32s31';arc.mkdir(parents=True)
    for name,code in [('a','extern void b(void); extern void xTaskCreate(void); extern void optional(void) __attribute__((weak)); void a(void){b();xTaskCreate();if(optional)optional();}'),('b','void b(void){}')]:
        src=p/(name+'.c');obj=p/(name+'.o');src.write_text(code)
        subprocess.run(['cc','-fno-pic','-fno-pie','-c',str(src),'-o',str(obj)],check=True)
        subprocess.run(['ar','rcs',str(arc/('lib'+name+'.a')),str(obj)],check=True)
    cmd=['python3',str(root/'tools/audit_wireless.py'),str(p),'--nm','nm']
    res=subprocess.check_output(cmd,text=True)
    assert 'ARCHIVES=2' in res and 'ABI_VERSION=0x00000009' in res and 'UNION_EXTERNAL_STRONG=1\nxTaskCreate' in res
    assert 'MYY_PARTIAL_CALLBACK_FIELDS=25' in res and 'VENDOR_SOURCE_FIELDS_NOT_BOUND=0' in res
    mp=p/'test.map';mp.write_text('esp-idf/freertos/libfreertos.a(tasks.c.obj)\nLOAD esp-idf/esp_wifi/libesp_wifi.a\nLOAD unrelated/libfoo.a\n')
    mapped=subprocess.check_output(cmd+['--map',str(mp)],text=True);assert 'MAP_ARCHIVE_NAME_CANDIDATES=2' in mapped and 'libfreertos.a' in mapped and 'libesp_wifi.a' in mapped
    assert 'UNION_EXTERNAL_WEAK=1\noptional' in res and 'RTOS_SYMBOL_CANDIDATES=1\nxTaskCreate' in res
    assert subprocess.run(cmd[:-1]+['nonexistent-nm'],capture_output=True).returncode==1
print('PASS wireless archive audit: synthetic ELF archives, union/weak/RTOS candidates, missing nm fail-closed')

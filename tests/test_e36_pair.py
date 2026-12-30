"""Exercise the actual HMI pairing/edit/arm predicates; verify host versions."""
from pathlib import Path
import re
import subprocess
import tempfile

root=Path(__file__).resolve().parents[1]
src=(root/"Core/Src/main.c").read_text()
host=(root/"scripts/e24_overnight.py").read_text()
header=(root/"Core/Inc/hmi_diag_data.h").read_text()
main_version=0x020016
version_parts=[int(re.search(r"#define HMI_FW_"+k+r" (\d+)u",header)[1]) for k in ("MAJOR","MINOR","PATCH")]
hmi_version=(version_parts[0]<<16)|(version_parts[1]<<8)|version_parts[2]
# Make the actual pair and all three host checks agree; keep exact-version
# rejection, never relax safety readiness to work around a version mismatch.
assert src.count("HMI_FW_PACKED")==5
assert [int(s,16) for s in re.findall(r'(0x[0-9a-f]+) if getattr\(args,"e43",False\)',host)]==[hmi_version,main_version,hmi_version]
assert "E39_CONTRACT" in src
body=src[src.index("bool e25_fresh("):src.index("void e15_app_prepare(")]
state_enum=re.search(r"enum \{E10_WAIT=.*?\};",(root/"Core/Inc/e10_live.h").read_text())[0]
save_enum=re.search(r"enum \{E25_SAVE=.*?\};",(root/"Core/Inc/e25_limits.h").read_text())[0]
preamble=state_enum+"\n"+save_enum+"\n"+r'''
#include <assert.h>
#include <stdio.h>
#include "hmi_diag_data.h"
static HmiLinkDiagnostics link_diag;
static uint32_t session=7,connected=1,paused=0,e25_stamp=100,e10_ui_state=E10_INHIBITED;
static uint32_t command_op,local_op,cal_busy,e15_ui_cal_open;
static uint32_t configured_id=1,request_id=1,requested_pending,main_arm_stamp,main_arm_blockers,last_denied_result;
static uint32_t e25_ui[12]={0,0,0,E25_SAVE};
static bool e25_seen=true,e25_synced=true,e25_pending=false,e25_rejected=false;
static void version(uint32_t v){
    link_diag.main_version[0]=v>>16;link_diag.main_version[1]=v>>8;link_diag.main_version[2]=v;
}
'''
tests=r'''
int main(void){
    link_diag.main_valid=true;link_diag.main_stamp=100;contract_peer=session;
    link_diag.main_contract=E39_CONTRACT;link_diag.main_caps=255;
    for(unsigned i=19;i<25;++i){
        version(0x020000+i);
        assert(e30_pair(100)&&e25_editable(100)&&e25_arm_ready(100)&&e37_blocker(100)==0);
    }
    link_diag.main_contract=0;
    assert(!e30_pair(100)&&!e25_editable(100)&&!e25_arm_ready(100)&&e37_blocker(100)==2);
    link_diag.main_contract=E39_CONTRACT+1;
    assert(!e30_pair(100)&&!e25_arm_ready(100));
    link_diag.main_contract=E39_CONTRACT;link_diag.main_caps=127;
    assert(!e30_pair(100)&&!e25_arm_ready(100));
    link_diag.main_caps=255;contract_peer=session-1;
    assert(!e30_pair(100)&&!e25_arm_ready(100));
    contract_peer=session;link_diag.main_valid=false;
    assert(!e25_editable(100)&&!e25_arm_ready(100));link_diag.main_valid=true;
    assert(!e25_editable(2600)&&!e25_arm_ready(2600));
    e25_pending=true;assert(!e25_editable(100)&&!e25_arm_ready(100));e25_pending=false;
    e25_ui[3]=E25_FULL;assert(!e25_editable(100)&&!e25_arm_ready(100));e25_ui[3]=E25_SAVE;
    e25_synced=false;assert(e25_editable(100)&&!e25_arm_ready(100));e25_synced=true;
    e10_ui_state=E10_RUNNING;assert(!e25_editable(100));e10_ui_state=E10_INHIBITED;
    paused=1;assert(!e25_editable(100)&&!e25_arm_ready(100));paused=0;
    assert(e25_editable(100)&&e25_arm_ready(100));
    main_arm_blockers=64;assert(e37_blocker(100)==19);
    main_arm_blockers=0;requested_pending=1;assert(e37_blocker(100)==12);
    puts("E39 actual pairing, edit/arm gates, incompatible contract/caps/stale peer and host version consistency PASS");
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/"test.c";p.write_text(preamble+body+tests)
    exe=Path(d)/"test"
    subprocess.run(["gcc","-Os","-std=c11","-Wall","-Wextra","-Werror","-pedantic",
                    "-I",str(root/"Core/Inc"),str(p),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

#!/usr/bin/env python3
"""E17 adaptive averaging and independent lamp-energy estimator acceptance."""
import argparse, copy, json, os, select, struct, termios, time, tty
import e11_capture as e11
from datetime import datetime
from pathlib import Path
from e09_capture import decode, LENS
LENS[0x34]=64
MAIN=0xe1710001; USB=0xe1710002; MAGIC=0x38314c45
WAIT,INHIBITED,ARMED,RUNNING,STOPPING,FAULT=range(6)
STATUS,RAW,CAL,METRICS,NV,CAL_INFO,USB_STATUS=16,17,18,19,20,21,32
POINTS=22
PRE,POST,I,ENERGY,CAP,PRE_EST,POST_EST,I_GAIN,RISING_V,SHORT=(1<<k for k in range(10))
MEASURE=25
E17=26
E18=28
E19_DIAG=29
E21_TIMING=30
E23_TRANSPORT=31
FAULT_DETAIL=27
IV,PRED,IV_SHORT,NEG,POWER,READY,NOMINAL,NEXT=(1<<k for k in range(8))
WINDOW_SCANS=500000

class BaseAnalyzer:
    def __init__(self):
        self.pending=bytearray();self.errors=[];self.discard=False
        self.status=None;self.raw=None;self.cal=None;self.metrics=None;self.usb=None;self.nv=None;self.cal_info=None;self.expect_reset=False;self.reboots=0;self.pre_save=None
        self.main_seq=None;self.last_uptime=None;self.wave_next=None;self.wave_gap_allowed=False
        self.wave_gaps=0;self.wave_samples=0;self.pulses=0;self.last_pulse=None
        self.captures=0;self.cap_offset=0;self.cap_id=None;self.cap_meta=None
        self.main_fault=None;self.fault_detail=None;self.estimates=[];self.extra=[];self.engineering=[];self.windows={};self.eng_latest=None;self.frames=0;self.reverse=0;self.events=[];self.prev_state=None;self.max_backlog=0
        self.link_diag=None;self.link_diag_frames=0;self.timing=None;self.transport=None
        self.metrics_worst={};self.status_count=0;self.points={};self.chunks={};self.scale=None;self.scales_checked=0
    def feed(self,data):
        for b in data:
            if b:
                if not self.discard:
                    if len(self.pending)>=127:self.errors.append("overlength");self.pending.clear();self.discard=True
                    else:self.pending.append(b)
            else:
                if self.pending and not self.discard:
                    try:self.frame(*decode(self.pending))
                    except (ValueError,struct.error) as e:self.errors.append(str(e))
                self.pending.clear();self.discard=False
    def frame(self,typ,seq,uptime,boot,p):
        self.frames+=1
        if boot==USB:
            if typ!=0x34:raise ValueError("USB type")
            v=struct.unpack("<16I",p)
            if v[:2]!=(MAGIC,USB_STATUS):raise ValueError("USB version")
            self.usb=dict(zip("session serial connected paused rx_bad seq_bad tx_bad backlog poll_cycles app_cycles usb_drops usb_peak usb_fail probe_missed".split(),v[2:]))
            self.max_backlog=max(self.max_backlog,self.usb["backlog"])
            return
        if boot!=MAIN:
            if typ not in (0x34,0x35):raise ValueError("unknown reverse frame")
            self.reverse+=1;return
        if self.last_uptime is not None and (uptime-self.last_uptime)&0xffffffff>=0x80000000:
            if not (self.expect_reset and self.nv and self.nv["save_result"]==1 and self.reboots==0):
                raise ValueError("unexpected Main uptime rollback")
            self.pre_save=dict(status=self.status,nv=self.nv,metrics=self.metrics,cal_info=self.cal_info)
            self.reboots+=1;self.main_seq=None;self.last_uptime=None;self.wave_next=None
            self.last_pulse=None;self.cap_id=None;self.cap_offset=0;self.prev_state=None
            self.link_diag=None;self.timing=None;self.transport=None
            self.status=self.raw=self.nv=self.cal_info=None;self.points.clear();self.chunks.clear();self.scale=None;self.estimates.clear();self.extra.clear();self.engineering.clear();self.windows.clear();self.eng_latest=None
        if self.main_seq is not None and seq!=(self.main_seq+1)&65535:raise ValueError(f"Main sequence gap: expected {(self.main_seq+1)&65535}, received {seq}")
        self.main_seq=seq
        if self.last_uptime is not None and (uptime-self.last_uptime)&0xffffffff>=0x80000000:raise ValueError("Main uptime rollback")
        self.last_uptime=uptime
        if typ==0x34:
            v=struct.unpack("<16I",p)
            if v[0]!=MAGIC:raise ValueError("control magic")
            op=v[1]
            if op==STATUS:
                d=dict(zip("peer cmd_id state cmd_result cmd_op configured pending fault scans pulses rises falls pin_low epoch".split(),v[2:]))
                d["cal_mode"]=bool(d["epoch"]&0x40000000);d["arm_ready"]=bool(d["epoch"]&0x80000000);d["uptime"]=uptime;self.status_count+=1
                if d["state"] in (WAIT,INHIBITED,FAULT) and d["pin_low"]!=1:raise ValueError("PA11 high while inhibited")
                if d["fault"]:self.main_fault=d["fault"]
                state=(d["peer"],d["state"])
                if state!=self.prev_state:
                    if self.prev_state is not None and d["peer"]!=self.prev_state[0] and self.wave_next is not None:self.wave_gap_allowed=True
                    self.events.append(dict(state=d["state"],peer=d["peer"],uptime=uptime,pulses=d["pulses"],scans=d["scans"]))
                    self.prev_state=state
                self.status=d
            elif op==RAW:
                self.raw=dict(zip("peer serial scans mean_bus_milli mean_i_milli mean_col_milli bus_range i_range col_range width_ticks period_ticks ipeak bus_last col_peak".split(),v[2:]))
                if any(self.raw[k]>4095000 for k in ("mean_bus_milli","mean_i_milli","mean_col_milli")):raise ValueError("raw ADC mean")
            elif op==CAL:
                self.cal=dict(zip("peer id result mask reference_mv raw_serial scans bus_mean_milli col_mean_milli bus_range col_range zero_mask preview_mask preview_id".split(),v[2:]))
            elif op==NV:
                self.nv=dict(zip("peer serial cap saved_mask generation zero_mask preview_mask preview_id scale_mask bus_mv col_mv slots_used save_result pin_bad".split(),v[2:]))
                if self.nv["pin_bad"]:raise ValueError("PA11 edge level readback mismatch")
                if not 1<=self.nv["cap"]<=60000 or self.nv["saved_mask"]&~7 or self.nv["scale_mask"]&~self.nv["saved_mask"]:raise ValueError("NV status")
            elif op==CAL_INFO:
                self.cal_info=dict(zip("peer generation saved_mask cap bus_zero bus_high bus_ref col_zero col_high col_ref pin_high_count pin_low_count pin_bad raw_serial".split(),v[2:]))
                if self.cal_info["pin_bad"]:raise ValueError("PA11 sampled edge mismatch")
            elif op==POINTS:
                peer, ident, flags, n, gain, maxerr = v[2:8]
                bit=flags&5;draft=bool(flags&8);valid=bool(flags&16);chunk=flags>>5
                count=min(4,max(0,n-4*chunk))
                if flags&~125 or bit not in (1,4) or n>10 or chunk>2 or (chunk and not count) or any(v[8+2*count:]):
                    raise ValueError("point report layout")
                key=(draft,bit);meta=(peer,ident,valid,n,gain,maxerr)
                part=[list(v[8+2*j:10+2*j]) for j in range(count)]
                if chunk==0:self.chunks[key]=(meta,part)
                elif key in self.chunks and self.chunks[key][0]==meta and len(self.chunks[key][1])==4*chunk:
                    self.chunks[key][1].extend(part)
                else:return
                points=self.chunks[key][1]
                if len(points)==n:
                    residuals=fit_residuals(points,gain,maxerr)
                    if valid and n<2:raise ValueError("invalid fit flags")
                    self.points[key]=dict(peer=peer,id=ident,valid=valid,points=list(points),
                        gain_q20=gain,max_residual_mv=maxerr,residuals_mv=residuals,received=time.monotonic())
                    del self.chunks[key]
            elif op==23:
                self.scale=dict(zip("peer serial generation bus_raw col_raw bus_mv col_mv mask extrap current_raw current_ma izero ihigh iref".split(),v[2:]))
                check(not self.scale["mask"]&~5 and not self.scale["extrap"]&~self.scale["mask"],"scale flags")
                x=max(0,self.scale["current_raw"]-self.scale["izero"])
                if self.scale["iref"]:
                    dx=self.scale["ihigh"]-self.scale["izero"]
                    check(dx>=20000,"current gain span")
                    ma=(x*self.scale["iref"]+dx//2)//dx
                else:ma=nominal_current_ma(self.scale["current_raw"],self.scale["izero"])
                check(self.scale["current_ma"]==ma,"current conversion mismatch")
                self.scale["received"]=time.monotonic()
            elif op==MEASURE:
                d=dict(zip("peer id generation flags pre_dv post_dv current_da energy_mj pulse_ms window_end power_dw window_count window_bad power_valid".split(),v[2:]))
                check(d["flags"]<=1023 and d["power_valid"] in (0,1) and d["window_bad"]<=d["window_count"],"engineering summary layout")
                check(d["power_valid"] or d["power_dw"]==0,"invalid average not zero")
                check(not d["power_valid"] or not d["window_bad"],"invalid pulse in valid average")
                self.eng_latest=d
                if d["window_end"]:
                    self.windows[d["window_end"]]=d
            elif op==E17:
                d=dict(zip("peer id generation flags iv_mj pred_mj residual_mean_dv residual_n end duration count bad power_dw next_mj".split(),v[2:]))
                check(d["flags"]<0x10000000 and d["residual_n"]<=4 and d["residual_mean_dv"]<=10000 and d["bad"]<=d["count"]<=320,"E17 report bounds")
                check(not d["duration"] or 500000<=d["duration"]<=20000000,"E17 averaging length")
                for flag,key in ((IV,"iv_mj"),(PRED,"pred_mj"),(POWER,"power_dw"),(NEXT,"next_mj")):
                    check(d["flags"]&flag or d[key]==0,"invalid E17 value: "+key)
                check(not d["flags"]&POWER or d["flags"]&READY and not d["bad"],"E17 power validity")
                self.estimates.append(d)
            elif op==E18:
                d=dict(zip("peer id flags lamp_power_dw col_on_dv col_off_dv end duration count bad generation r0 r1 r2".split(),v[2:]))
                check(d["flags"]<=7 and d["bad"]<=d["count"]<=320 and d["r0"]<=4095 and d["r1"]<=4095,"E18 report bounds")
                check(not d["duration"] or 500000<=d["duration"]<=20000000,"E18 averaging length")
                for flag,key in ((1,"lamp_power_dw"),(2,"col_on_dv"),(4,"col_off_dv")):
                    check(d["flags"]&flag or not d[key],"E18 invalid value "+key)
                check(not d["flags"]&1 or not d["bad"],"E18 lamp-power validity")
                self.extra.append(d)
            elif op==E19_DIAG:
                peer,reason,*words=v[2:]
                info,reset,stop_ms,stop_pulses=words[8:]
                check(reason<=8 and reset<=255,"E19 diagnostic layout")
                self.link_diag=dict(peer=peer,reason=reason,main_version=[(info>>16)&255,(info>>8)&255,info&255],main_caps=info>>24,main_reset=reset,stop_ms=stop_ms,stop_pulses=stop_pulses,rx=dict(zip("valid crc frame type_len loss seq_gap dup_order timeout".split(),words[:8])))
                self.link_diag_frames+=1
            elif op==E21_TIMING:
                self.timing=dict(zip("peer fault stage flags cndtr frontier timer block_cycles last_comm_cycles max_comm_cycles max_entry_lag_scans fault_entry_lag_scans last_comm_stage max_block_cycles".split(),v[2:]))
                check(self.timing["stage"]<=3 and self.timing["flags"]<=3,"E21 timing layout")
            elif op==E23_TRANSPORT:
                self.transport=dict(zip("peer fault chain_starts idle_starts dma_done tx_bytes high_peak wave_peak cap_peak dropped_high dropped_pulse dropped_wave dropped_capture pipe_used".split(),v[2:]))
                check(self.transport["pipe_used"]<=2,"E23 TX pipeline layout")
            elif op==FAULT_DETAIL:
                self.fault_detail=dict(zip("peer fault capture_bad edge_overflow edge_order_bad dropped_high dropped_pulse dropped_wave dropped_capture high_peak wave_peak cap_peak block_cycles load_cycles".split(),v[2:]))
                check(self.fault_detail["fault"]>0,"unexpected zero fault detail")
            elif op==METRICS:
                self.metrics=dict(zip("peer serial adc_status block_cycles process_cycles dma_lag edge_errors rx_losses tx_errors dropped wave_samples capture_edges commits changes".split(),v[2:]))
                for k in ("block_cycles","process_cycles","dma_lag","edge_errors","tx_errors","dropped","rx_losses"):
                    self.metrics_worst[k]=max(self.metrics_worst.get(k,0),self.metrics[k])
            else:raise ValueError("unexpected Main control op")
        elif typ==0x38:
            first,step,n=struct.unpack_from("<IHB",p)
            if step!=50 or not 1<=n<=16 or p[7] or any(p[8+6*n:]):raise ValueError("wave layout")
            if any(x>4095 for x in struct.unpack_from("<"+"H"*(3*n),p,8)):raise ValueError("wave ADC range")
            if self.wave_next is not None and first!=self.wave_next:
                if not self.wave_gap_allowed:raise ValueError("unaccounted wave gap")
                self.wave_gap_allowed=False;self.wave_gaps+=1
            self.wave_next=(first+step*n)&0xffffffff;self.wave_samples+=n
        elif typ==0x37:
            if not 1<=p[0]<=3:raise ValueError("pulse count")
            for i in range(p[0]):
                values=struct.unpack_from("<III8HI",p,4+i*32)
                d=dict(zip("id first n raw_i raw_pre raw_post raw_col pre_dv post_dv current_da flags energy_mj".split(),values))
                ident=d["id"]
                if self.last_pulse is not None and ident!=(self.last_pulse+1)&0xffffffff:raise ValueError("pulse record order")
                check(self.nv and self.scale,"pulse before calibration metadata")
                validate_pulse(d,self.nv,self.scale,self.points)
                self.engineering.append(d)
                self.last_pulse=ident;self.pulses+=1
        elif typ==0x39:
            cid,pid,anchor,off,n,rise=struct.unpack_from("<IIIHBB",p)
            if not 1<=n<=15 or rise>1 or off>=128 or off+n>128:raise ValueError("capture layout")
            if off==0:
                if self.cap_offset:raise ValueError("capture interrupted")
                self.cap_id=cid;self.cap_meta=(pid,anchor,rise)
            if self.cap_id!=cid or self.cap_meta!=(pid,anchor,rise) or off!=self.cap_offset:raise ValueError("capture parts")
            self.cap_offset+=n
            if self.cap_offset==128:self.cap_offset=0;self.captures+=1
        elif typ==0x36:
            # Engineering-unit voltage, current, energy and power remain invalid.
            valid=struct.unpack_from("<H",p,26)[0]
            if valid & ~0x1801 or p[22] not in (2,3) or not p[23]&8:raise ValueError("unexpected engineering validity/output")
        else:raise ValueError("unexpected Main frame")
    def summary(self):
        return dict(errors=self.errors,timing=self.timing,transport=self.transport,link_diag=self.link_diag,link_diag_frames=self.link_diag_frames,status=self.status,raw=self.raw,calibration=self.cal,metrics=self.metrics,
                    metrics_worst=self.metrics_worst,hmi=self.usb,max_hmi_backlog=self.max_backlog,nv=self.nv,cal_info=self.cal_info,reboots=self.reboots,pre_save=self.pre_save,
                    frames=self.frames,reverse_frames=self.reverse,wave_samples=self.wave_samples,
                    intentional_wave_gaps=self.wave_gaps,pulse_records=self.pulses,captures=self.captures,events=self.events,engineering=self.engineering,windows=list(self.windows.values()),latest_engineering=self.eng_latest,estimates=self.estimates,extra=self.extra,main_fault=self.main_fault,fault_detail=self.fault_detail)


def check(condition, message):
    if not condition:
        raise ValueError(message)


class Analyzer(BaseAnalyzer):
    def __init__(self):
        super().__init__()
        self.tele = None
        self.usb_at = self.status_at = self.info_at = self.nv_at = self.metrics_at = 0
        self.first_usb_uptime = self.usb_uptime = self.first_main_uptime = None
        self.cal_events = []
        self.last_cal_key = None;self.allow_output=False;self.status_log=[];self.armed_seen=False

    def frame(self, typ, seq, uptime, boot, p):
        if boot == MAIN:
            if self.first_main_uptime is None:
                self.first_main_uptime = uptime
            check(self.allow_output or typ not in (0x37, 0x39), "unexpected pulse or edge capture")
            if typ == 0x36 and not self.allow_output:
                check(p[22] in (2,3), "reported output not inhibited")
        before = self.reboots
        super().frame(typ, seq, uptime, boot, p)
        now = time.monotonic()
        if self.reboots != before:
            self.tele = None
            self.usb_at = self.info_at = self.nv_at = self.status_at = self.metrics_at = 0
        if boot == USB:
            if self.first_usb_uptime is None:
                self.first_usb_uptime = uptime
            self.usb_uptime = uptime
            self.usb_at = now
        elif boot == MAIN:
            if typ == 0x36:
                peer, _, config = struct.unpack_from("<III", p)
                self.tele = dict(peer=peer, configured=config,
                                 cap=struct.unpack_from("<H", p, 108)[0], width=struct.unpack_from("<I",p,12)[0], frequency=struct.unpack_from("<H",p,16)[0],
                                 accepted=bool(p[23] & 128))
            elif typ == 0x34:
                op = struct.unpack_from("<I", p, 4)[0]
                if op == e11.STATUS:
                    s = self.status
                    if not self.allow_output:check(s["state"] in (e11.WAIT, e11.INHIBITED, e11.STOPPING)
                          and s["pin_low"] == 1 and not (s["pulses"] or s["rises"] or s["falls"]),
                          "unexpected output activity")
                    if self.allow_output:
                        if s["state"] in (ARMED,RUNNING):
                            check(not s["cal_mode"] and s["cmd_op"]==2 and s["cmd_result"]==0 or self.armed_seen and not s["cal_mode"],"output without explicit ARM")
                            self.armed_seen=True
                        elif s["state"] in (WAIT,INHIBITED,FAULT):self.armed_seen=False
                        key=(s["peer"],s["cmd_id"],s["state"],s["cmd_result"],s["cal_mode"],s["arm_ready"])
                        if not self.status_log or key!=self.status_log[-1][0]:self.status_log.append((key,dict(s)))
                    self.status_at = now
                elif op == e11.CAL_INFO:
                    self.info_at = now
                    check(self.allow_output or not (self.cal_info["pin_high_count"] or self.cal_info["pin_low_count"]),
                          "unexpected pin edges")
                elif op == e11.NV:
                    self.nv_at = now
                elif op == e11.METRICS:
                    self.metrics_at = now
                elif op == e11.CAL:
                    c = self.cal
                    key = (c["peer"], c["id"])
                    if key != self.last_cal_key:
                        self.cal_events.append(dict(c))
                        self.last_cal_key = key

    def settled(self):
        now = time.monotonic()
        s, u, nv, ci, t = self.status, self.usb, self.nv, self.cal_info, self.tele
        return (all((s, u, nv, ci, t, self.raw)) and
                now-self.usb_at < 1.5 and now-self.status_at < .5 and
                now-self.info_at < 1 and now-self.nv_at < 1 and
                s["state"] == e11.INHIBITED and s["peer"] and s["configured"] and not s["pending"]
                and u["connected"] == 1 and not u["paused"]
                and s["peer"] == u["session"] == nv["peer"] == ci["peer"] == t["peer"]
                and t["accepted"] and t["configured"] == s["configured"]
                and nv["generation"] == ci["generation"] and nv["cap"] == ci["cap"])

    def record(self):
        return {k: self.cal_info[k] for k in RECORD_KEYS}

    def summary(self):
        return dict(super().summary(), telemetry=self.tele, cal_events=self.cal_events,
                    first_usb_uptime=self.first_usb_uptime, last_usb_uptime=self.usb_uptime,
                    first_main_uptime=self.first_main_uptime)


class Port:
    def __init__(self, path):
        self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        self.old = termios.tcgetattr(self.fd)
        tty.setraw(self.fd)
        termios.tcflush(self.fd, termios.TCIFLUSH)

    def send(self, command):
        data = (command+"\n").encode("ascii")
        check(os.write(self.fd, data) == len(data), "short USB command")

    def read(self):
        if not select.select([self.fd], [], [], .1)[0]:
            return b""
        try:
            data = os.read(self.fd, 65536)
        except BlockingIOError:
            return b""
        if not data:
            raise OSError("USB disconnected unexpectedly")
        return data

    def close(self):
        try:
            self.send("STREAM STOP")
        except (OSError, ValueError):
            pass
        try:
            termios.tcsetattr(self.fd, termios.TCSANOW, self.old)
        except (OSError, termios.error):
            pass
        os.close(self.fd)

def fit_residuals(points, gain, maxerr):
    """Independently reproduce exact integer coefficient and residuals."""
    n = len(points)
    if n == 0:
        check(gain == maxerr == 0, "empty fit metadata")
        return []
    check(points[0][1] == 0 and points[0][0] <= 20000, "zero point")
    if n == 1:
        check(gain == maxerr == 0, "zero-only fit metadata")
        return [0]
    zero = points[0][0]
    for i, (raw, mv) in enumerate(points[1:], 1):
        check(zero+50000 <= raw <= 4090000 and 10000 <= mv <= 1000000 and
              raw > points[i-1][0] and mv > points[i-1][1], "invalid fit point")
    xx = sum((raw-zero)**2 for raw, _ in points[1:])
    xy = sum((raw-zero)*mv for raw, mv in points[1:])
    check(gain == ((xy << 20)+xx//2)//xx and gain > 0, "gain disagreement")
    residuals = [0, 0] if n == 2 else [
        ((raw-zero)*gain+(1<<19))//(1<<20)-mv for raw, mv in points]
    check(maxerr == max(map(abs, residuals)), "residual disagreement")
    return residuals


def point_snapshot(a, draft):
    """Both reports must be fresh and match current preview ID/generation."""
    meta = a.nv
    if not meta or not a.status:
        return None
    token = meta["preview_id"] if draft else meta["generation"]
    mask = meta["preview_mask"] if draft else meta["saved_mask"]
    found = {}
    for bit, name in ((1, "bus"), (4, "col")):
        p = a.points.get((draft, bit))
        if (not p or p["peer"] != a.status["peer"] or p["id"] != token or
                time.monotonic()-p["received"] > 5 or p["valid"] != bool(mask&bit)):
            return None
        found[name] = {k:p[k] for k in ("valid","points","gain_q20","max_residual_mv","residuals_mv")}
    return found


def canonical_raw(raw):return (((raw*16+500)//1000)*1000+8)//16

def piecewise(points,raw):
    check(len(points)>=2 and raw<4095000,"scale input")
    if raw<=points[0][0]:return 0
    i=1
    while i+1<len(points) and raw>points[i][0]:i+=1
    x,y=points[i-1];z,w=points[i];dx=z-x
    return y+((raw-x)*(w-y)+dx//2)//dx


def voltage_dv(points,raw):
    if not points or raw>=4095:return None,False
    mv=piecewise(points,1000*raw)
    if mv>1000000:return None,False
    return (mv+50)//100,1000*raw>points[-1][0]

def validate_pulse(d,nv,scale,points):
    f=d["flags"];n=d["n"]
    check(f<=1023 and all(0<=d[k]<=4095 for k in ("raw_i","raw_pre","raw_post","raw_col")),"pulse flags/raw range")
    check(bool(f&SHORT)==(n<25),"short pulse flag")
    if nv["saved_mask"]&1:
        fit=points.get((False,1))
        check(fit and fit["valid"] and fit["id"]==nv["generation"],"missing stored bus fit")
        pts=fit["points"]
    else:pts=[]
    for key,bit,ex in (("pre",PRE,PRE_EST),("post",POST,POST_EST)):
        dv,est=voltage_dv(pts,d["raw_"+key])
        check(bool(f&bit)==(dv is not None) and d[key+"_dv"]==(dv or 0) and bool(f&ex)==est,"pulse voltage conversion/validity")
    i_valid=bool(n and d["raw_i"]<4095 and nv["saved_mask"]&2)
    check(bool(f&I)==i_valid and bool(f&I_GAIN)==(i_valid and bool(scale["iref"])),"pulse current validity")
    x=max(0,d["raw_i"]*1000-scale["izero"])
    if scale["iref"]:
        dx=scale["ihigh"]-scale["izero"];ma=(x*scale["iref"]+dx//2)//dx
    else:ma=nominal_current_ma(d["raw_i"]*1000,scale["izero"])
    check(d["current_da"]==((ma+50)//100 if i_valid else 0),"pulse peak conversion")
    rising=bool(f&PRE and f&POST and d["post_dv"]>d["pre_dv"])
    check(bool(f&RISING_V)==rising,"rising bus flag")
    valid=bool(n and (f&(PRE|POST|CAP|PRE_EST|POST_EST|RISING_V))==(PRE|POST|CAP))
    # E32 can mark a strictly limited zero-floor one-code reversal valid
    # for display with ENERGY + RISING_V. E31 recordings remain accepted.
    quantized=bool(f&ENERGY and rising and n and
                   (f&(PRE|POST|CAP|PRE_EST|POST_EST))==(PRE|POST|CAP) and
                   d["raw_pre"]==0 and d["raw_post"]==1 and d["pre_dv"]==0 and d["post_dv"]<=3)
    check(bool(f&ENERGY)==(valid or quantized),"pulse energy validity")
    mj=(nv["cap"]*(d["pre_dv"]**2-d["post_dv"]**2)+100000)//200000 if valid else 0
    check(d["energy_mj"]==mj,"pulse energy mismatch")

def verify_engineering(a):
    check(len(a.engineering)==a.status["pulses"] and len(a.engineering)>0,"per-pulse engineering record count")
    check(a.eng_latest and a.eng_latest["id"]==a.status["pulses"],"latest engineering pulse ID")
    last=a.engineering[-1]
    for k in ("flags","pre_dv","post_dv","current_da","energy_mj"):
        check(a.eng_latest[k]==last[k],"engineering summary mismatch: "+k)
    checked=0
    for end,w in a.windows.items():
        group=[p for p in a.engineering if 0<(end-p["first"]-p["n"])&0xffffffff<=WINDOW_SCANS]
        bad=sum(not (p["flags"]&ENERGY) for p in group)
        check(w["window_count"]==len(group) and w["window_bad"]==bad,"one-second window count mismatch")
        if w["power_valid"]:
            check(w["power_dw"]==(sum(p["energy_mj"] for p in group)+50)//100,"one-second average mismatch")
        checked+=1
    check(checked>0,"missing power windows")
    return dict(pulses=len(a.engineering),windows=checked,valid_energy=sum(bool(d["flags"]&ENERGY) for d in a.engineering),
                valid_current=sum(bool(d["flags"]&I) for d in a.engineering),valid_windows=sum(w["power_valid"] for w in a.windows.values()))

def connected_record(a):
    if not (a.settled() and a.metrics and time.monotonic()-a.metrics_at < 1 and
            a.metrics["peer"] == a.status["peer"] and a.raw["peer"] == a.status["peer"]):
        return None
    fits = point_snapshot(a, False)
    if fits is None or not a.scale or time.monotonic()-a.scale["received"]>1 or a.scale["peer"]!=a.status["peer"] or a.scale["generation"]!=a.nv["generation"]:
        return None
    for bit,name in ((1,"bus"),(4,"col")):
        if a.scale["mask"]&bit:
            pts=fits[name]["points"];raw=a.scale[name+"_raw"]
            check(fits[name]["valid"] and a.scale[name+"_mv"]==piecewise(pts,raw),"piecewise conversion mismatch")
            check(bool(a.scale["extrap"]&bit)==(raw>pts[-1][0]),"extrapolation flag mismatch")
            a.scales_checked+=1
    if a.nv["saved_mask"]&5 and not a.scales_checked:return None
    check(a.nv["saved_mask"] == a.cal_info["saved_mask"], "stored mask mismatch")
    check(a.metrics["dma_lag"] <= 1 and all(a.metrics[k] == 0 for k in
          ("edge_errors","tx_errors","dropped")), "Main transport/acquisition errors")
    check(not (a.usb["tx_bad"] or a.usb["usb_drops"] or a.usb["usb_fail"]), "HMI transport errors")
    return dict(generation=a.nv["generation"],cap=a.nv["cap"],mask=a.nv["saved_mask"],
                slots=a.nv["slots_used"],fits=fits,configured_cap=a.tele["cap"],current={k:a.scale[k] for k in ("izero","ihigh","iref")})


def nominal_current_ma(raw_milli, zero_milli=0):
    # Original Main strobe.c ip_max * 44 / 273 A per ADC count.
    # Here input is milli-count and output is mA. Diagnostic only.
    return (max(0, raw_milli-zero_milli)*44+136)//273


def summarize(a):
    s=a.summary();s["scale_checks"]=a.scales_checked;s["scale"]=a.scale
    if a.raw:
        s["nominal_current_diagnostic_ma"]=nominal_current_ma(a.raw["mean_i_milli"])
        s["current_calibrated"]=bool(a.nv and a.nv["saved_mask"]&2)
    s["point_reports"]={f"{'candidate' if d else 'stored'}_{b}":
        {k:v for k,v in p.items() if k!="received"} for (d,b),p in a.points.items()}
    return s


def show_points(fits):
    for name, fit in fits.items():
        print(f"{name.upper()}: {len(fit['points'])} points, global linear-fit max residual "
              f"{fit['max_residual_mv']/1000:.3f} V",flush=True)
        for (raw,mv),err in zip(fit["points"],fit["residuals_mv"]):
            print(f"  {mv/1000:8.3f} V  {raw/1000:9.3f} counts  linear-fit residual {err/1000:+.3f} V",flush=True)


def collect(args, raw, report, cycle, expected=None, after_hold=None):
    a=Analyzer();a.expect_reset=bool((args.calibrate or args.current_zero or args.current_gain) and cycle==1)
    port=Port(args.port)
    start=phase_at=time.monotonic();last_start=start-2
    phase="USB preflight";stable=None;baseline=None;announced=None;seen=0;hold_verified=False
    try:
        while time.monotonic()-start<args.timeout:
            now=time.monotonic()
            check(not a.errors,"frame validation failed")
            check(not a.main_fault,"Main fault before stress: "+str(a.main_fault))
            if phase=="USB preflight":
                if now-last_start>=1:
                    port.send("STREAM START");last_start=now
                if a.usb:
                    print("Ready: power Main logic ON if OFF; leave HMI running.",flush=True)
                    phase="connect";phase_at=now
            elif phase=="connect":
                rec=connected_record(a)
                if rec:
                    check(rec["cap"]==rec["configured_cap"],"cap not adopted")
                    if cycle==1:
                        baseline=rec;report["before"]=rec
                        print(f"Existing record: generation {rec['generation']}, occupied slots {rec['slots']}, cap {rec['cap']} uF.",flush=True)
                        show_points(rec["fits"])
                        if args.calibrate or args.current_zero or args.current_gain:
                            check(rec["slots"]+2<=32,"journal lacks two blank slots")
                            if args.current_zero or args.current_gain:print("SET > CALIBRATE V / I; tap CHANNEL until CURRENT. Verify zero current, RESET + CAPTURE ZERO." + (" Then OPTIONAL GAIN (A), enter measured reference; APPLY." if args.current_gain else " Leave gain nominal. Wait for terminal before save."),flush=True)
                            else:
                                print(f"Use HMI SET > CALIBRATE V / I; capture ZERO once per channel, then add {str(args.points-1) if args.points else '1 to 9'} distinct measured references. Do not save until the terminal confirms both fits.",flush=True)
                            phase="operator"
                        else:
                            check(rec["generation"],"saved record required for read-only check")
                            expected=rec;phase="hold"
                    else:
                        check(a.first_main_uptime<=2000 and a.first_main_uptime<report["cycle1"]["status"]["uptime"],"Main did not appear to restart")
                        check(rec==expected,"complete stored record changed after power cycle")
                        phase="hold"
                    phase_at=now
            elif phase=="operator":
                for c in a.cal_events[seen:]:
                    print(f"Capture: mask={c['mask']} reference={c['reference_mv']/1000:g} units, BUS={c['bus_mean_milli']/1000:g} counts, COL={c['col_mean_milli']/1000:g} counts, preview mask={c['preview_mask']}",flush=True)
                seen=len(a.cal_events)
                if a.reboots:
                    check(expected is not None,"save before verified preview")
                    pre=a.pre_save
                    check(pre["status"]["cmd_op"]==5 and pre["status"]["cmd_result"]==0 and
                          pre["nv"]["generation"]==expected["generation"],"unexpected save")
                    phase="hold";phase_at=now
                elif a.nv and a.nv["save_result"]==2:
                    raise ValueError("flash save failed")
                elif a.status and a.status["cmd_op"] in (5,6) and a.status["cmd_result"]==0:
                    check(expected is not None,"save before verified preview")
                elif a.settled():
                    draft=point_snapshot(a,True)
                    if args.current_zero or args.current_gain:
                        captures=[c for c in a.cal_events if c["peer"]==a.status["peer"] and c["mask"]==2 and c["result"]==0 and c["preview_mask"]&2]
                        zeros=[c for c in captures if not c["reference_mv"]]
                        highs=[c for c in captures if c["reference_mv"]]
                        if a.nv["preview_mask"]&2 and zeros and (not args.current_gain or highs and highs[-1]["id"]>zeros[-1]["id"]):
                            z=zeros[-1]["bus_mean_milli"];h=highs[-1] if args.current_gain else None
                            if not args.current_gain and highs and highs[-1]["id"]>zeros[-1]["id"]:raise ValueError("gain capture in zero-only test")
                            expected=dict(generation=baseline["generation"]+1,cap=a.tele["cap"],mask=baseline["mask"]|2,slots=baseline["slots"]+2,
                                          fits=baseline["fits"],configured_cap=a.tele["cap"],current=dict(izero=z,ihigh=h["bus_mean_milli"] if h else 0,iref=h["reference_mv"] if h else 0))
                            if expected!=announced:
                                announced=expected;print("Current candidate verified:",expected["current"],"Remove stimulus. Tap REVIEW / SAVE FIT then CONFIRM SAVE + RESET.",flush=True)
                        else:expected=None
                    elif draft and a.nv["preview_mask"]&5==5 and all(2<=len(f["points"])<=10 and (args.points is None or len(f["points"])==args.points) for f in draft.values()):
                        for bit,name in ((1,"bus"),(4,"col")):
                            for adc,ref in draft[name]["points"]:
                                check(any(c["peer"]==a.status["peer"] and c["result"]==0 and c["mask"]&bit and c["reference_mv"]==ref and
                                          canonical_raw(c[name+"_mean_milli"])==adc and (c["preview_mask"] if ref else c["zero_mask"])&bit for c in a.cal_events),"preview point lacks capture evidence")
                        expected=dict(generation=baseline["generation"]+1,cap=a.tele["cap"],mask=baseline["mask"]|5,
                                      slots=baseline["slots"]+2,fits=draft,configured_cap=a.tele["cap"],current=baseline["current"])
                        if expected!=announced:
                            announced=expected;show_points(draft)
                            print("Review points. Select BUS + COL, remove stimulus, tap REVIEW / SAVE FIT then CONFIRM SAVE + RESET.",flush=True)
                    else:expected=None
            elif phase=="hold":
                rec=connected_record(a)
                if rec:
                    check(rec==expected,"stored record, fit or configured cap changed")
                    check(not a.nv["zero_mask"] and not a.nv["preview_mask"] and not a.nv["save_result"]
                          and a.status["cmd_op"]==1,"unexpected calibration or save activity")
                    if stable is None:stable=now
                    if now-stable>=3:
                        report[f"cycle{cycle}_verified"]=True;report["expected"]=expected
                        report[f"cycle{cycle}"]=copy.deepcopy(summarize(a));report["phase"]=phase;hold_verified=True
                        if after_hold:
                            # Preserve the same open CDC connection, stream sequence and
                            # partial COBS packet across the read-only/interlock boundary.
                            after_hold(a,port)
                        return expected
                else:stable=None
            if phase!="operator" and now-phase_at>30:raise ValueError("timeout: "+phase)
            data=port.read()
            if data:raw.write(data);a.feed(data)
        raise ValueError("timeout: "+phase)
    finally:
        port.close()
        if not hold_verified:
            report[f"cycle{cycle}"]=summarize(a);report["phase"]=phase


def self_test():
    check(fit_residuals([[7,0],[218412,60500]],((218405*60500<<20)+218405**2//2)//218405**2,0)==[0,0],"legacy fit")
    pts=[[20,0],[1333353,400000],[2000020,600000],[2666687,800000]]
    xx=sum((x-20)**2 for x,_ in pts[1:]);xy=sum((x-20)*y for x,y in pts[1:])
    g=((xy<<20)+xx//2)//xx
    err=[((x-20)*g+(1<<19))//(1<<20)-y for x,y in pts]
    assert fit_residuals(pts,g,max(map(abs,err)))==err
    try:fit_residuals(pts,g+1,0)
    except ValueError:pass
    else:raise AssertionError("bad gain accepted")
    a=Analyzer()
    p=struct.pack("<16I",MAGIC,POINTS,7,3,17,4,g,max(map(abs,err)),*[x for pair in pts for x in pair])
    a.frame(0x34,0,0,MAIN,p)
    assert a.points[(False,1)]["points"]==pts
    # Exercise all three chunks and exact interpolation on the accepted E13 points.
    pts=[[0,0]]+[[j*400000,j*110000] for j in range(1,10)]
    xx=sum(x*x for x,_ in pts);xy=sum(x*y for x,y in pts)
    g=((xy<<20)+xx//2)//xx;err=[((x*g+(1<<19))>>20)-y for x,y in pts]
    for chunk in range(3):
        part=pts[chunk*4:chunk*4+4];vals=[x for pair in part for x in pair]+[0]*(8-2*len(part))
        a.frame(0x34,1+chunk,1+chunk,MAIN,struct.pack("<16I",MAGIC,POINTS,7,4,17|(chunk<<5),10,g,max(map(abs,err)),*vals))
    assert a.points[(False,1)]["points"]==pts
    actual=[[33,0],[773627,208400],[1638605,430700],[2440920,633000]]
    assert all(piecewise(actual,x)==y for x,y in actual)
    assert piecewise(actual,1206116)==319550
    assert nominal_current_ma(62000)==9993
    assert nominal_current_ma(62010,10)==9993
    # E19 additive diagnostic control frame, including no recorded stop.
    a=Analyzer()
    p=struct.pack("<16I",MAGIC,E19_DIAG,7,0,*range(8),0x01020001,0x14,0,0)
    a.frame(0x34,0,100,MAIN,p)
    assert a.link_diag["main_version"]==[2,0,1] and a.link_diag["main_caps"]==1
    assert a.link_diag["main_reset"]==0x14 and a.link_diag["rx"]["timeout"]==7
    assert a.summary()["link_diag_frames"]==1
    a.frame(0x34,1,110,MAIN,struct.pack("<16I",MAGIC,E19_DIAG,7,6,*range(8),0x01020001,0x14,105,12))
    assert a.link_diag["reason"]==6 and a.link_diag["stop_pulses"]==12
    a.frame(0x34,2,120,MAIN,struct.pack("<16I",MAGIC,E21_TIMING,0,7,3,1,123,456,789,60107,12000,18000,3,2,5,60107))
    assert a.timing["stage"]==3 and a.summary()["timing"]["fault"]==7
    print("E17/E19/E21 point and diagnostic wire decoding, independent regression/residual and nominal current checks PASS")


def verify_e17(a, config):
    pulses={p["id"]:p for p in a.engineering}
    check(len(pulses)>=6,"insufficient pulses")
    check(len(pulses)==a.status["pulses"],"missing pulse records")
    duration=(100000000+config["frequency"]-1)//config["frequency"] if config["frequency"]<200 else 500000
    reports=[d for d in a.estimates if d["duration"]==duration and d["id"] in pulses]
    check(reports,"missing E17 records")
    checked=0;iv_ids=set();pred_ids=set();power_windows=0
    h=[];prior={}
    for pid,p in sorted(pulses.items()):
        prior[pid]=(len(h),(sum(h)+len(h)//2)//len(h) if h else 0)
        if p["flags"]&ENERGY and not p["flags"]&RISING_V:h=(h+[p["post_dv"]])[-4:]
        else:h=[]
    for d in reports:
        p=pulses[d["id"]]
        check((d["residual_n"],d["residual_mean_dv"])==prior[d["id"]],"residual history mismatch")
        if d["flags"]&IV:
            iv_ids.add(d["id"])
            check(p["n"]>0,"integral of empty pulse")
        if d["flags"]&PRED:
            check(d["residual_n"]>0 and p["pre_dv"]>=d["residual_mean_dv"],"prediction validity")
            expect=(a.nv["cap"]*(p["pre_dv"]**2-d["residual_mean_dv"]**2)+100000)//200000
            check(d["pred_mj"]==expect,"prediction arithmetic")
            pred_ids.add(d["id"])
        # This test has no pulses before the final accepted config. A report
        # may precede a buffered pulse frame; checks run after stable disarm.
        if d["flags"]&READY:
            group=[p for p in pulses.values() if ((d["end"]-p["first"]-p["n"])&0xffffffff)<d["duration"]]
            check(d["count"]==len(group),"rolling count")
            bad=sum(not(p["flags"]&ENERGY) for p in group)
            check(d["bad"]==bad,"rolling invalid count")
            if d["flags"]&POWER:
                expect=(sum(p["energy_mj"] for p in group)*5000+d["duration"]//2)//d["duration"]
                check(d["power_dw"]==expect,"rolling power")
                power_windows+=1
            checked+=1
    check(iv_ids==set(pulses),"not all long pulse integrals received/valid")
    check(power_windows>0,"no valid rolling average")
    check(all(p["n"]>=190000 for p in pulses.values()),"not long-pulse stress profile")
    check(a.metrics_worst["block_cycles"]<76800 and a.metrics_worst["dma_lag"]<=1,"DMA processing budget")
    check(all(a.metrics_worst[k]==0 for k in ("edge_errors","tx_errors","dropped")),"transport/acquisition error")
    return dict(pulses=len(pulses),iv_valid=len(iv_ids),pred_valid=len(pred_ids),windows_checked=checked,
        power_windows_valid=power_windows,window_scans=duration,block_cycles=a.metrics_worst["block_cycles"],deadline_cycles=76800,
        note="IV arithmetic covered by native waveform replay; HV-off hardware validates data path and workload only.")

def long_pulse_test(args,raw,report,a,port):
    raw.write(a.pending)
    def pump():
        data=port.read()
        if data:raw.write(data);a.feed(data)
        if a.main_fault or a.fault_detail:
            deadline=time.monotonic()+1.5
            while not a.fault_detail and time.monotonic()<deadline:
                data=port.read()
                if data:raw.write(data);a.feed(data)
            raise ValueError("Main fault: "+str(a.main_fault)+" detail: "+str(a.fault_detail))
        check(not a.errors,"frame validation: "+str(a.errors[:3]))
    def wait(pred,label,timeout=90):
        end=time.monotonic()+timeout
        while time.monotonic()<end:
            pump()
            if a.status and time.monotonic()-a.status_at<.5 and pred():return
        raise ValueError("timeout: "+label)
    try:
        print("HV OFF. On HMI HOME set 1.00 Hz, 400.000 ms (leave cap unchanged).",flush=True)
        wait(lambda:a.settled() and a.tele["frequency"]==100 and a.tele["width"]==400000,"stress config")
        config=dict(a.tele);a.allow_output=True
        print("HOME > ENABLE OUTPUT, then confirm ONCE. Leave HMI untouched; automatic disarm after six completed pulses.",flush=True)
        wait(lambda:a.status["pulses"]>=6,"six pulses")
        port.send("BENCH DISARM")
        wait(lambda:a.status["state"]==INHIBITED and a.status["pin_low"] and a.status["rises"]==a.status["falls"],"final disarm")
        count=a.status["pulses"]
        wait(lambda:a.estimates and a.estimates[-1]["id"]==count and a.eng_latest and a.eng_latest["id"]==count and len(a.engineering)==count,"all pulse reports")
        # Get one complete post-stop rolling window and late packets.
        deadline=time.monotonic()+2.5
        while time.monotonic()<deadline:
            pump();check(a.status["state"]==INHIBITED and a.status["pin_low"] and a.status["pulses"]==count,"unexpected pulse after disarm")
        report["engineering_verified"]=verify_e17(a,config)
        iv={d["id"]:d["iv_mj"] for d in a.estimates if d["flags"]&IV}
        powers=0
        for d in a.extra:
            if not(d["flags"]&1) or d["duration"]!=report["engineering_verified"]["window_scans"]:continue
            group=[p for p in a.engineering if ((d["end"]-p["first"]-p["n"])&0xffffffff)<d["duration"]]
            check(len(group)==d["count"],"E18 rolling count")
            check(all(p["id"] in iv for p in group),"E18 missing IV records")
            expect=(sum(iv[p["id"]] for p in group)*5000+d["duration"]//2)//d["duration"]
            check(d["lamp_power_dw"]==expect,"E18 rolling lamp power")
            powers+=1
        check(powers>0,"E18 missing valid lamp-power windows")
        report["engineering_verified"]["lamp_power_windows_valid"]=powers
        print("PASS: adaptive window / integral records / prediction / DMA stress.",flush=True)
    finally:
        try:port.send("BENCH DISARM")
        except (ValueError,OSError):pass
        report["stress"]=summarize(a)

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port",default="/dev/ttyACM0")
    ap.add_argument("--out",default="e18-run-"+datetime.now().strftime("%Y%m%d-%H%M%S"))
    ap.add_argument("--timeout",type=float,default=300)
    ap.add_argument("--self-test",action="store_true")
    args=ap.parse_args()
    if args.self_test:self_test();return 0
    args.calibrate=args.current_zero=args.current_gain=False
    paths=[Path(args.out+x) for x in (".json",".wire.bin",".stress.wire.bin")]
    if any(p.exists() for p in paths):ap.error("output exists; choose another --out")
    report=dict(pass_all=False,errors=[])
    try:
        print("E18 measurements only. Physical PA11 enabled only after confirmation. HV OFF, external calibration source disconnected.",flush=True)
        def after(a,port):
            with paths[2].open("xb") as raw:long_pulse_test(args,raw,report,a,port)
        with paths[1].open("xb") as raw:collect(args,raw,report,1,after_hold=after)
        report["pass_all"]=True
    except (ValueError,OSError,termios.error,EOFError,KeyboardInterrupt) as exc:
        report["errors"].append(str(exc) or "interrupted");print("FAIL:",report["errors"][-1],flush=True)
    finally:
        paths[0].write_text(json.dumps(report,indent=2)+"\n");print("Report:",paths[0],flush=True)
    return 0 if report["pass_all"] else 1

if __name__=="__main__":raise SystemExit(main())


"""Synthetic wire tests for the E13 host-only readback collector."""
import binascii
import io
import struct
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

# Repository layout and standalone development layout.
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import e17_capture as e


def encode(typ, seq, uptime, boot, payload):
    raw = struct.pack("<BBHII", typ, len(payload), seq, uptime, boot) + payload
    raw += struct.pack("<H", binascii.crc_hqx(raw, 65535))
    out = bytearray([0])
    at = 0
    for value in raw:
        if value == 0:
            out[at] = len(out) - at
            at = len(out)
            out.append(0)
        else:
            out.append(value)
    out[at] = len(out) - at
    out.append(0)
    return bytes(out)


class FakePort:
    def __init__(self, clock, peer, generation=3, cap=5, slots=3,
                 high=218412, configured_cap=None, cmd_op=1, first_main=0,
                 saved_mask=5, save_result=0, pin_low=1, hold_change=False):
        self.clock, self.peer, self.gen, self.cap, self.slots = clock, peer, generation, cap, slots
        self.high, self.configured_cap = high, cap if configured_cap is None else configured_cap
        self.cmd_op, self.first_main = cmd_op, first_main
        self.saved_mask, self.save_result, self.pin_low = saved_mask, save_result, pin_low
        self.hold_change = hold_change
        self.seq = self.step = 0
        self.sent = []

    def send(self, command):
        self.sent.append(command)

    def close(self):
        self.send("STREAM STOP")

    def read(self):
        self.clock[0] += .25
        self.step += 1
        peer, step = self.peer, self.step
        uptime = self.first_main + max(0, (step-2)*250)
        def usb(connected):
            p = struct.pack("<16I", e.MAGIC, e.e11.USB_STATUS, peer, step, connected,
                            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
            return encode(0x34, step, 3000+step*250, e.USB, p)
        if step == 1:
            return usb(0)
        def frame(typ, payload):
            data = encode(typ, self.seq, uptime, e.MAIN, payload)
            self.seq += 1
            return data
        def control(op, *values):
            return frame(0x34, struct.pack("<16I", e.MAGIC, op, *values))
        tele = bytearray(110)
        struct.pack_into("<III", tele, 0, peer, 0, 1)
        tele[22] = 3
        tele[23] = 8 | 128
        struct.pack_into("<H", tele, 108, self.configured_cap)
        high = self.high+1 if self.hold_change and step >= 6 else self.high
        return b"".join((
            control(e.e11.STATUS, peer, 1, 1, 0, self.cmd_op, 1, 0, 0,
                    uptime*500, 0, 0, 0, self.pin_low, 1),
            control(e.e11.RAW, peer, step, 50176, 7, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0),
            control(e.e11.METRICS, peer, step, 1, 18000, 13000, 1, 0, 0, 0, 0, 0, 0, 1, 0),
            control(e.e11.NV, peer, step, self.cap, self.saved_mask, self.gen, 0, 0, 0,
                    self.saved_mask, 0, 0, self.slots, self.save_result, 0),
            control(e.e11.CAL_INFO, peer, self.gen, self.saved_mask, self.cap, 7, high, 60500,
                    4, 237061, 60500, 0, 0, 0, step),
            frame(0x36, tele),
            control(23,peer,step,self.gen,7,4,0,0,self.saved_mask,0,0,0,0,0,0),
            self.point_packet(control,peer,1,7,high,60500),
            self.point_packet(control,peer,4,4,237061,60500),
            usb(1),
        ))

    def point_packet(self, control, peer, bit, zero, high, ref):
        if not self.saved_mask&bit:
            return control(e.POINTS,peer,self.gen,bit,0,0,0,0,0,0,0,0,0,0,0)
        dx=high-zero
        gain=((dx*ref<<20)+dx*dx//2)//(dx*dx)
        return control(e.POINTS,peer,self.gen,bit|16,2,gain,0,zero,0,high,ref,0,0,0,0)



class ReadOnlyTest(unittest.TestCase):
    def setUp(self):
        self.clock = [100.0]
        self.args = SimpleNamespace(port="fake", timeout=30, calibrate=False, current_zero=False, current_gain=False, points=4)
        self.report = {}

    def collect(self, cycle, expected=None, **changes):
        port = FakePort(self.clock, peer=900+cycle, **changes)
        with patch.object(e, "Port", return_value=port), \
             patch.object(e.time, "monotonic", side_effect=lambda: self.clock[0]):
            try:
                return e.collect(self.args, io.BytesIO(), self.report, cycle, expected=expected)
            finally:
                self.assertEqual(port.sent, ["STREAM START", "STREAM STOP"])

    def test_exact_record_recovery(self):
        expected = self.collect(1)
        self.assertEqual(expected["generation"], 3)
        self.assertEqual(expected["slots"], 3)
        self.assertEqual(expected["cap"], 5)
        self.assertEqual(self.collect(2, expected), expected)
        self.assertTrue(self.report["cycle1_verified"])
        self.assertTrue(self.report["cycle2_verified"])

    def test_changed_generation_or_coefficients_or_slot_or_cap(self):
        expected = self.collect(1)
        for changes in (dict(generation=4), dict(high=218413), dict(slots=4), dict(cap=6)):
            with self.subTest(changes=changes), self.assertRaisesRegex(ValueError, "changed after power cycle"):
                self.collect(2, expected, **changes)

    def test_unacknowledged_cap(self):
        with self.assertRaisesRegex(ValueError, "cap not adopted"):
            self.collect(1, configured_cap=400)

    def test_unexpected_save(self):
        for changes in (dict(cmd_op=5), dict(save_result=1)):
            with self.subTest(changes=changes), self.assertRaisesRegex(ValueError, "unexpected calibration or save"):
                self.collect(1, **changes)

    def test_record_changed_during_hold(self):
        with self.assertRaisesRegex(ValueError, "stored record, fit or configured cap changed"):
            self.collect(1, hold_change=True)

    def test_no_previous_calibration(self):
        with self.assertRaisesRegex(ValueError, "saved record required"):
            self.collect(1, saved_mask=0, generation=0)

    def test_already_running_baseline(self):
        expected=self.collect(1, first_main=2500)
        with self.assertRaisesRegex(ValueError,"Main did not appear to restart"):
            self.collect(2,expected,first_main=2500)

    def test_output_activity(self):
        with self.assertRaisesRegex(ValueError, "frame validation"):
            self.collect(1, pin_low=0)

    def test_continuous_handoff(self):
        port=FakePort(self.clock,peer=901)
        def after_hold(a,active_port):
            self.assertIs(active_port,port)
            self.assertEqual(port.sent,["STREAM START"])
            old=a.main_seq
            a.feed(port.read())
            self.assertFalse(a.errors)
            self.assertGreater(a.main_seq,old)
            self.assertTrue(self.report["cycle1_verified"])
        with patch.object(e,"Port",return_value=port) as factory, patch.object(e.time,"monotonic",side_effect=lambda:self.clock[0]):
            e.collect(self.args,io.BytesIO(),self.report,1,after_hold=after_hold)
        factory.assert_called_once()
        self.assertEqual(port.sent,["STREAM START","STREAM STOP"])

    def test_handoff_gap_not_ignored(self):
        port=FakePort(self.clock,peer=901)
        def after_hold(a,active_port):
            port.seq+=1
            a.feed(port.read())
            self.assertIn("Main sequence gap",a.errors[0])
            raise ValueError("interlock failure")
        with patch.object(e,"Port",return_value=port),patch.object(e.time,"monotonic",side_effect=lambda:self.clock[0]):
            with self.assertRaisesRegex(ValueError,"interlock failure"):
                e.collect(self.args,io.BytesIO(),self.report,1,after_hold=after_hold)
        self.assertTrue(self.report["cycle1_verified"])
        self.assertEqual(self.report["cycle1"]["errors"],[])
        self.assertEqual(port.sent,["STREAM START","STREAM STOP"])


class InterlockStatusTest(unittest.TestCase):
    def status(self, a, seq, state, op, result, flags=0, pin_low=1):
        p=struct.pack("<16I",e.MAGIC,e.STATUS,1,seq+1,state,result,op,1,0,0,1000,0,0,0,pin_low,flags)
        a.feed(encode(0x34,seq,seq*50,e.MAIN,p))
    def test_explicit_arm_and_calibration(self):
        a=e.Analyzer();a.allow_output=True
        self.status(a,0,e.INHIBITED,9,0,0x80000000)
        self.assertTrue(a.status["arm_ready"])
        self.status(a,1,e.RUNNING,2,0)
        self.assertFalse(a.errors)
        self.status(a,2,e.STOPPING,7,0,0x40000000)
        self.status(a,3,e.INHIBITED,7,0,0x40000000)
        self.assertTrue(a.status["cal_mode"])
        self.status(a,4,e.RUNNING,2,0,0x40000000)
        self.assertIn("output without explicit ARM",a.errors)
    def test_unconfirmed_output(self):
        a=e.Analyzer();a.allow_output=True
        self.status(a,0,e.RUNNING,2,1)
        self.assertIn("output without explicit ARM",a.errors)

class EngineeringTest(unittest.TestCase):
    def test_pulse(self):
        nv={"saved_mask":3,"generation":1,"cap":5}
        points={(False,1):{"points":[[0,0],[3000000,900000]],"valid":True,"id":1}}
        scale={"izero":0,"ihigh":0,"iref":0}
        d=dict(id=1,first=100,n=50,raw_i=62,raw_pre=2000,raw_post=1000,raw_col=0,pre_dv=6000,post_dv=3000,current_da=100,flags=31,energy_mj=675)
        e.validate_pulse(d,nv,scale,points)
        with self.assertRaisesRegex(ValueError,"energy mismatch"):
            e.validate_pulse(dict(d,energy_mj=676),nv,scale,points)
        nv["saved_mask"]=2
        e.validate_pulse(dict(d,pre_dv=0,post_dv=0,flags=20,energy_mj=0),nv,scale,points)
        with self.assertRaisesRegex(ValueError,"voltage"):
            e.validate_pulse(d,nv,scale,points)
    def test_average(self):
        a=e.Analyzer();a.status={"pulses":2}
        d=dict(first=100,n=50,flags=8,energy_mj=675,pre_dv=6000,post_dv=3000,current_da=100)
        a.engineering=[dict(d,id=1),dict(d,id=2,first=499950)]
        a.eng_latest=dict(a.engineering[-1])
        a.windows={500000:dict(window_count=1,window_bad=0,power_valid=1,power_dw=7),
                   1000000:dict(window_count=1,window_bad=0,power_valid=1,power_dw=7)}
        self.assertEqual(e.verify_engineering(a)["valid_energy"],2)
        a.windows[500000]["power_dw"]=8
        with self.assertRaisesRegex(ValueError,"average mismatch"):e.verify_engineering(a)


class E17Test(unittest.TestCase):
    def test_fault_detail(self):
        a=e.Analyzer();a.allow_output=True
        vals=[0,0,0,0,0,1,0,4,16,8,59920,46000]
        a.feed(encode(0x34,0,30,e.MAIN,struct.pack("<16I",e.MAGIC,e.FAULT_DETAIL,7,14,*vals)))
        self.assertEqual(a.errors,[])
        self.assertEqual(a.fault_detail["fault"],14)
        self.assertEqual(a.fault_detail["dropped_wave"],1)

    def test_decode(self):
        a=e.Analyzer()
        p=struct.pack("<16I",e.MAGIC,e.E17,7,1,2,e.IV|e.READY|e.POWER,120,0,0,0,1000000,1000000,1,0,5,0)
        a.feed(encode(0x34,0,100,e.MAIN,p))
        self.assertEqual(a.errors,[])
        self.assertEqual(a.estimates[0]["iv_mj"],120)
        q=bytearray(p);struct.pack_into("<I",q,20,0)
        a.feed(encode(0x34,1,101,e.MAIN,q))
        self.assertIn("invalid E17 value: iv_mj",a.errors)
    def test_rolling(self):
        a=e.Analyzer();a.nv={"cap":5};a.status={"pulses":6}
        a.metrics_worst=dict(block_cycles=40000,dma_lag=1,edge_errors=0,tx_errors=0,dropped=0)
        for j in range(6):
            edge=1000000+j*500000
            a.engineering.append(dict(id=j+1,first=edge-200000,n=200000,flags=e.ENERGY,energy_mj=500,pre_dv=6000,post_dv=4000))
            count=min(j+1,2)
            a.estimates.append(dict(id=j+1,flags=e.IV|e.POWER|e.READY|(e.PRED if j else 0),
                iv_mj=490,pred_mj=500 if j else 0,residual_mean_dv=4000 if j else 0,residual_n=min(j,4),
                end=edge,duration=1000000,count=count,bad=0,power_dw=(count*500+100)//200))
        self.assertEqual(e.verify_e17(a,{"frequency":100})["iv_valid"],6)
        a.estimates[3]["power_dw"]+=1
        with self.assertRaisesRegex(ValueError,"rolling power"):
            e.verify_e17(a,{"frequency":100})
if __name__ == "__main__":
    unittest.main()

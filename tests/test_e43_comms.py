import sys
import binascii
import struct
import unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
from e43_comms import Observer, group_delta, counter_delta
from e18_capture import MAIN,USB,MAGIC

def wire(op, seq, words, peer=7, ident=0, boot=MAIN, uptime=100):
    p=struct.pack("<16I",MAGIC,op,peer,ident,*words)
    raw=struct.pack("<BBHII",0x34,64,seq,uptime,boot)+p
    raw+=struct.pack("<H",binascii.crc_hqx(raw,0xffff))
    out=bytearray([0]);i=0
    for b in raw:
        if b:out.append(b)
        else:out[i]=len(out)-i;i=len(out);out.append(0)
    out[i]=len(out)-i
    return bytes(out)+b"\0"

class CommsTests(unittest.TestCase):
    def test_counter_delta(self):
        self.assertEqual(counter_delta(3,5),2)
        self.assertIsNone(counter_delta(5,3))
        self.assertIsNone(counter_delta(None,3))
    def test_cross_session(self):
        a={"peer":1,"uptime":100,"ore":4}
        self.assertEqual(group_delta(a,dict(a,ore=6)),{"ore":2})
        self.assertIsNone(group_delta(a,dict(a,peer=2)))
        self.assertIsNone(group_delta(a,dict(a,uptime=1)))
    def test_corruption_resynchronizes(self):
        o=Observer()
        o.feed(b"partial\x00"+b"\xff"*600+b"\x00\x02\x00")
        self.assertEqual(o.decode_errors,2)
        self.assertEqual(len(o.events),2)
        self.assertFalse(o.packet)
    def test_valid_frames_gaps_and_counters(self):
        o=Observer()
        status=[1,0,0,1,0,0,1,0,0,0,1,0]
        o.feed(b"\0"+wire(16,1,status))
        o.feed(wire(29,2,[0]*8+[0x020016|255<<24,0x3901<<16,0,0]))
        o.feed(wire(41,3,[0]*12))
        o.feed(wire(39,1,[0]*12,ident=0x02011c,boot=USB))
        o.feed(wire(40,2,[0]*12,ident=0x02011c,boot=USB))
        o.feed(wire(42,3,[0]*12,ident=0x02011c,boot=USB))
        o.sample()
        self.assertIsNotNone(o.baseline)
        o.feed(wire(41,5,[1,0,2]+[0]*9,uptime=101))
        self.assertEqual(o.monitor.stream_errors,1)
        self.assertEqual(o.report()["deltas"]["main_uart"]["ne"],2)
        self.assertTrue(any(e["reason"]=="main_uart" for e in o.events))
        o.feed(wire(41,5,[1,0,2]+[0]*9,uptime=101)) # duplicate
        self.assertEqual(o.monitor.stream_errors,2)
        o.feed(wire(16,6,status,peer=8,uptime=102))
        self.assertIsNone(o.report()["deltas"]["main_uart"])
    def test_no_baseline_no_rates(self):
        o=Observer()
        self.assertIsNone(o.report()["observed_rises"])
        self.assertTrue(all(x is None for x in o.report()["deltas"].values()))
if __name__=="__main__":
    unittest.main()

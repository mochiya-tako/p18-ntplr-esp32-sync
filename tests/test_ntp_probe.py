import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location('probe', Path(__file__).parents[1] / 'tools/ntp_probe.py')
probe = importlib.util.module_from_spec(spec)
spec.loader.exec_module(probe)


class ProtocolTests(unittest.TestCase):
    def packet(self, t1):
        packet = bytearray(48)
        packet[0], packet[1] = 0x24, 1
        packet[24:32] = probe.timestamp(t1)
        packet[32:40] = probe.timestamp(t1 + .02)
        packet[40:48] = probe.timestamp(t1 + .03)
        return packet

    def test_offset_and_delay_across_2036_era(self):
        for t1 in (1795658400., 2208988800.):
            result = probe.decode(self.packet(t1), probe.timestamp(t1), t1, t1 + .05)
            self.assertAlmostEqual(result['offset_ms'], 0, places=3)
            self.assertAlmostEqual(result['delay_ms'], 40, places=3)

    def test_reject_faults(self):
        t1 = 1795658400.
        original = self.packet(t1)
        cases = [original[:47]]
        for index, value in ((0, 0xe4), (0, 0x23), (1, 0), (1, 16), (24, 0xff)):
            packet = original.copy()
            packet[index] = value
            cases.append(packet)
        packet = original.copy()
        packet[40:48] = bytes(8)
        cases.append(packet)
        for packet in cases:
            with self.subTest(packet=packet), self.assertRaises(ValueError):
                probe.decode(packet, probe.timestamp(t1), t1, t1 + .05)


if __name__ == '__main__':
    unittest.main()

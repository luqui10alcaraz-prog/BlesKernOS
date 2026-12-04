#!/usr/bin/env python3
import unittest
from wine_startup_cpu import parse_registers,symbol_ranges
class Tests(unittest.TestCase):
    def test_regs(self):
        self.assertEqual(parse_registers("EIP=0018045d EFL=00000202 CPL=0"),(0x18045d,0))
        self.assertEqual(parse_registers("EIP=7f001234 CPL=3"),(0x7f001234,3))
        with self.assertRaises(ValueError):parse_registers("EIP=bad")
    def test_symbols(self):
        self.assertEqual(symbol_ranges("00100000 00000010 t foo\n00100010 00000000 t empty\n00100020 00000020 B data\n"),[(0x100000,0x100010,"foo")])
if __name__=="__main__":unittest.main()

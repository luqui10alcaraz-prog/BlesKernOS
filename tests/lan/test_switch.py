#!/usr/bin/env python3
"""Check the isolated test DHCP server's packet construction."""
import struct
from ethernet_switch import TestSwitch

request=bytearray(300)
request[:3]=b'\x01\x01\x06'
request[4:8]=b'\x01\x02\x03\x04'
request[28:34]=bytes.fromhex('525400900001')
request[236:240]=b'\x63\x82\x53\x63'
request[240:244]=bytes((53,1,1,255))
udp=struct.pack('!HHHH',68,67,308,0)+request
ip=struct.pack('!BBHHHBBH4s4s',0x45,0,20+len(udp),0,0,64,17,0,b'\0'*4,b'\xff'*4)
frame=b'\xff'*6+request[28:34]+b'\x08\x00'+ip+udp
offer=TestSwitch.dhcp(frame)
assert offer and offer[14+20+8+16:14+20+8+20]==bytes((10,9,0,10))
assert offer[14+20+8+240:14+20+8+243]==bytes((53,1,2))
assert TestSwitch.checksum(offer[14:34])==0
request[242]=3
frame=frame[:14+20+8]+request
ack=TestSwitch.dhcp(frame)
assert ack[14+20+8+240:14+20+8+243]==bytes((53,1,5))
print('PASS isolated DHCP OFFER/ACK construction and IP checksum')

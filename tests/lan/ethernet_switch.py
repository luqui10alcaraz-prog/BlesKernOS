"""Small isolated QEMU socket-netdev switch with a test-only DHCP server."""
import selectors
import socket
import struct
import threading

class TestSwitch:
    def __init__(self,ports=(45202,45203)):
        self.selector=selectors.DefaultSelector()
        self.buffers={}
        self.stop_event=threading.Event()
        self.send_lock=threading.Lock()
        self.dns_replies={}
        self.listeners=[]
        for port in ports:
            sock=socket.socket();sock.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1)
            sock.bind(('127.0.0.1',port));sock.listen(1);sock.setblocking(False)
            self.listeners.append(sock);self.selector.register(sock,selectors.EVENT_READ,None)
        self.thread=threading.Thread(target=self.run,daemon=True)
        self.thread.start()

    @staticmethod
    def checksum(data):
        if len(data)&1: data+=b'\0'
        total=sum(struct.unpack('!%dH'%(len(data)//2),data))
        while total>>16: total=(total&0xffff)+(total>>16)
        return (~total)&0xffff

    @staticmethod
    def dhcp(frame):
        if len(frame)<14+20+8+240 or frame[12:14]!=b'\x08\x00': return None
        ip=frame[14:]; hlen=(ip[0]&15)*4
        if ip[0]>>4!=4 or hlen<20 or ip[9]!=17 or len(ip)<hlen+8+240: return None
        udp=ip[hlen:]
        if udp[:4]!=struct.pack('!HH',68,67): return None
        request=udp[8:]
        if request[0:3]!=b'\x01\x01\x06' or request[236:240]!=b'\x63\x82\x53\x63': return None
        options=request[240:];pos=0;kind=0
        while pos<len(options):
            key=options[pos];pos+=1
            if key==255: break
            if key==0: continue
            if pos>=len(options): return None
            n=options[pos];pos+=1
            if pos+n>len(options): return None
            if key==53 and n==1: kind=options[pos]
            pos+=n
        if kind not in (1,3): return None
        mac=request[28:34]
        if mac[:5]!=bytes.fromhex('5254009000') or mac[5] not in (1,2): return None
        server=bytes((10,9,0,1)); ipaddr=bytes((10,9,0,9+mac[5]))
        bootp=bytearray(300);bootp[0:3]=b'\x02\x01\x06';bootp[4:8]=request[4:8]
        bootp[10:12]=request[10:12];bootp[16:20]=ipaddr;bootp[20:24]=server
        bootp[28:44]=request[28:44];bootp[236:240]=b'\x63\x82\x53\x63'
        opts=bytes((53,1,2 if kind==1 else 5,54,4))+server+bytes((1,4,255,255,255,0,3,4))+server+bytes((6,8))+server+bytes((10,9,0,2))+bytes((51,4,0,0,14,16,255))
        bootp[240:240+len(opts)]=opts
        udp=struct.pack('!HHHH',67,68,8+len(bootp),0)+bootp
        header=struct.pack('!BBHHHBBH4s4s',0x45,0,20+len(udp),0,0,64,17,0,server,b'\xff'*4)
        checksum=TestSwitch.checksum(header)
        header=header[:10]+struct.pack('!H',checksum)+header[12:]
        return b'\xff'*6+bytes.fromhex('02424b000001')+b'\x08\x00'+header+udp

    @staticmethod
    def arp(frame):
        if len(frame)<42 or frame[12:22]!=bytes.fromhex('08060001080006040001'): return None
        target=frame[38:42]
        if target not in (bytes((10,9,0,1)),bytes((10,9,0,2))): return None
        mac=bytes.fromhex('02424b0000')+bytes((target[3],))
        sender_mac=frame[22:28]; sender_ip=frame[28:32]
        arp=bytes.fromhex('0001080006040002')+mac+target+sender_mac+sender_ip
        return sender_mac+mac+b'\x08\x06'+arp

    @staticmethod
    def dns(frame):
        if len(frame)<14+20+8+17 or frame[12:14]!=b'\x08\x00': return None
        ip=frame[14:]; hlen=(ip[0]&15)*4
        server=bytes((10,9,0,2))
        if ip[0]>>4!=4 or hlen<20 or ip[9]!=17 or ip[16:20]!=server or len(ip)<hlen+8+17: return None
        udp=ip[hlen:]; source,dest,length,_=struct.unpack('!HHHH',udp[:8])
        if dest!=53 or length<25 or length>len(udp): return None
        query=udp[8:length]
        if query[2:4]!=b'\x01\x00' or query[4:6]!=b'\x00\x01': return None
        pos=12
        while pos<len(query) and query[pos]:
            n=query[pos];pos+=1
            if n>63 or pos+n>len(query): return None
            pos+=n
        if pos+5>len(query): return None
        question=query[12:pos+5]
        if question[-4:]!=b'\x00\x01\x00\x01': return None
        reply=query[:2]+bytes.fromhex('81800001000100000000')+question+bytes.fromhex('c00c000100010000001e0004')+bytes((10,9,0,99))
        packet=struct.pack('!HHHH',53,source,8+len(reply),0)+reply
        target=ip[12:16]
        header=struct.pack('!BBHHHBBH4s4s',0x45,0,20+len(packet),0,0,64,17,0,server,target)
        header=header[:10]+struct.pack('!H',TestSwitch.checksum(header))+header[12:]
        return frame[6:12]+bytes.fromhex('02424b000002')+b'\x08\x00'+header+packet

    def send(self,sock,frame):
        try:
            with self.send_lock: sock.sendall(struct.pack('!I',len(frame))+frame)
        except OSError: pass

    def inject_malformed_discovery(self):
        src=bytes((10,9,0,99));mac=bytes.fromhex('02424b000063')
        packet=bytearray(b'BKLN'+bytes((1,0,2,0))+mac+src+b'\0'*4+bytes((1,1,0,1))+b'XGO')
        variants=[b'',b'BKLN',bytes(packet[:25])]
        for offset,value in ((0,0),(4,2),(7,1),(17,100),(22,255),(26,0)):
            changed=packet[:];changed[offset]=value;variants.append(bytes(changed))
        peers=list(self.buffers)
        for payload in variants*4:
            udp=struct.pack('!HHHH',37291,37291,8+len(payload),0)+payload
            ip=struct.pack('!BBHHHBBH4s4s',0x45,0,20+len(udp),0,0,64,17,0,src,b'\xff'*4)
            ip=ip[:10]+struct.pack('!H',self.checksum(ip))+ip[12:]
            frame=b'\xff'*6+mac+b'\x08\x00'+ip+udp
            for peer in peers: self.send(peer,frame)
        return len(peers)

    def run(self):
        while not self.stop_event.is_set():
            for key,_ in self.selector.select(.2):
                if key.data is None:
                    conn,_=key.fileobj.accept();conn.settimeout(.5)
                    self.buffers[conn]=bytearray();self.selector.register(conn,selectors.EVENT_READ,True)
                    continue
                conn=key.fileobj
                try: data=conn.recv(8192)
                except BlockingIOError: continue
                except OSError: data=b''
                if not data:
                    self.selector.unregister(conn);self.buffers.pop(conn,None);conn.close();continue
                buf=self.buffers[conn];buf.extend(data)
                while len(buf)>=4:
                    length=struct.unpack('!I',buf[:4])[0]
                    if length<14 or length>2048:
                        self.selector.unregister(conn);self.buffers.pop(conn,None);conn.close();break
                    if len(buf)<4+length: break
                    frame=bytes(buf[4:4+length]);del buf[:4+length]
                    for peer in list(self.buffers):
                        if peer is not conn: self.send(peer,frame)
                    reply=self.dhcp(frame)
                    if reply: self.send(conn,reply)
                    reply=self.arp(frame)
                    if reply: self.send(conn,reply)
                    reply=self.dns(frame)
                    if reply:
                        target='.'.join(str(part) for part in reply[30:34])
                        self.dns_replies[target]=self.dns_replies.get(target,0)+1
                        self.send(conn,reply)

    def close(self):
        self.stop_event.set();self.thread.join(timeout=3)
        print('Test DNS replies:',self.dns_replies)
        for conn in list(self.buffers): conn.close()
        for listener in self.listeners: listener.close()
        self.selector.close()

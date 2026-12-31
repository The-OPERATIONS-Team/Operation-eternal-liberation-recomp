"""Two-process integration test. Use a disposable local RPCN instance with account creation enabled."""
import os, sys, tempfile
import hashlib, secrets, socket, ssl, struct, subprocess, time
from pathlib import Path
if len(sys.argv) not in (3, 4):
    sys.exit("Usage: test-p2p.py RPCN_DIRECTORY PROBE_EXE [default-mesh|password|tus]")
rpcn=Path(sys.argv[1]).resolve()
exe=Path(sys.argv[2]).resolve()
dll = Path(os.environ.get('RPCN_TEST_DLL', exe.with_name('rpcn-protobuf.dll')))
if not dll.is_file():
    sys.exit('Set RPCN_TEST_DLL to the ABI 7 DLL or place it next to the probe')
work=tempfile.TemporaryDirectory(dir=exe.parent)
base=Path(work.name)
port=43133
cert=rpcn/'cert.pem'
fingerprint=hashlib.sha256(ssl.PEM_cert_to_DER_cert(cert.read_text())).digest()
ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
ctx.check_hostname=False
ctx.load_verify_locations(cafile=str(cert))
children=[]
def read(sock,n):
    data=b''
    while len(data)<n:
        b=sock.recv(n-len(data))
        if not b: raise EOFError()
        data+=b
    return data
def packet(sock):
    typ,cmd,length,ident=struct.unpack('<BHIQ',read(sock,15))
    return typ,cmd,ident,read(sock,length-15)
def start(exe,args,cwd,log):
    with log.open('w') as output:
        p=subprocess.Popen([str(exe),*args],cwd=cwd,stdout=output,stderr=subprocess.STDOUT,creationflags=subprocess.CREATE_NO_WINDOW)
    children.append(p)
    return p
def wait_server(srv):
    for _ in range(100):
        try:
            with socket.create_connection(('127.0.0.1',port),.3): break
        except OSError:
            assert srv.poll() is None
            time.sleep(.1)
    else:
        raise RuntimeError('Local RPCN did not start')
    assert srv.poll() is None
try:
    with socket.socket() as check:
        check.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
        check.bind(('127.0.0.1', port))
    srv=start(rpcn/'rpcn.exe',[],rpcn,base/'p2p-server.log')
    wait_server(srv)
    for role in ('host','guest'):
        d=base/('p2p-'+role)
        d.mkdir(exist_ok=True)
        who='AciM'+secrets.token_hex(4)
        pw=secrets.token_hex(30) if role=='host' else '  瀵嗙爜=;' + secrets.token_hex(72) + '  '
        digest=hashlib.pbkdf2_hmac('sha3_256', pw.encode('utf-8'),
            b"No matter where you go, everybody's connected.", 200_000).hex().upper()
        with socket.create_connection(('127.0.0.1',port),5) as raw, ctx.wrap_socket(raw,server_hostname='localhost') as sock:
            assert packet(sock) == (3, 0, 0, struct.pack('<I', 34))
            body=b'\0'.join([who.encode(),digest.encode(),who.encode(),b'https://example.invalid/avatar',who.encode()+b'@example.invalid',b''])
            sock.sendall(struct.pack('<BHIQ',0,2,15+len(body),1)+body)
            assert packet(sock)[3][0]==0
        # config.ini is resolved relative to the process image.
        (d/exe.name).write_bytes(exe.read_bytes())
        (d/'rpcn-protobuf.dll').write_bytes(dll.read_bytes())
        ip='127.0.0.2' if role=='host' else '127.0.0.3'
        (d/'config.ini').write_text(f'[RPCN]\nBindAddress={ip}\nHost=127.0.0.1\nPort={port}\nNpId={who}\nPassword="{pw}"\n',
                                   encoding='utf-8')
        log=base/('p2p-'+role+'.log')
        if sys.argv[3:] == ['tus']:
            with (d/'config.ini').open('a') as ini:
                ini.write('[GameServer]\nUrl=http://127.0.0.1\n')
            for mode in ('write', 'read'):
                child=start(d/exe.name,[mode],d,log)
                assert child.wait(30)==0,log.read_text()
                marker = 'Protobuf DLL ABI 7 loaded'
                assert marker in log.read_text(),log.read_text()
                print('TUS',mode,'passed',marker)
                if mode == 'write':
                    srv.terminate()
                    srv.wait(5)
                    srv=start(rpcn/'rpcn.exe',[],rpcn,base/'tus-restart.log')
                    wait_server(srv)
            sys.exit(0)
        restart = role == 'host' and len(sys.argv) == 3
        if restart:
            (d/'restart-server').touch()
        child=start(d/exe.name,[role,*sys.argv[3:]],d,log)
        if role=='host':
            host=child
            if restart:
                for _ in range(120):
                    if 'ready for restart' in log.read_text(): break
                    assert host.poll() is None, log.read_text()
                    time.sleep(.1)
                else: raise RuntimeError('Host login failed')
                srv.terminate()
                srv.wait(5)
                srv=start(rpcn/'rpcn.exe',[],rpcn,base/'p2p-restart.log')
            for _ in range(280):
                if 'host ready' in log.read_text(): break
                assert host.poll() is None,log.read_text()
                time.sleep(.1)
            else: raise RuntimeError('Host did not create room')
            if restart:
                assert 'Reconnected (protocol 34)' in log.read_text()
                assert 'post-reconnect search passed' in log.read_text()
    probes = ((host, base/'p2p-host'), (child, base/'p2p-guest'))
    for _ in range(100):
        logs = [(base/f'{directory.name}.log').read_text() for _, directory in probes]
        if all('datagram peer ready' in output for output in logs):
            marker = 'Protobuf DLL ABI 7 loaded'
            assert all(marker in output for output in logs), logs
            break
        assert all(proc.poll() is None for proc, _ in probes), '\n'.join(logs)
        time.sleep(.1)
    else:
        raise RuntimeError('Peers did not both become ready for datagrams\n' + '\n'.join(logs))
    for _, directory in probes:
        (directory/'send-datagrams').touch()
    assert child.wait(18)==0,(base/'p2p-host.log').read_text() + log.read_text()
    assert host.wait(18)==0,(base/'p2p-host.log').read_text()
    endpoint=hashlib.sha256(f'127.0.0.1:{port}'.encode()).hexdigest()
    for role in ('host','guest'):
        assert (base/f'p2p-{role}'/'rpcn-trust'/f'{endpoint}.sha256').read_bytes()==fingerprint
    for output in ((base/'p2p-host.log').read_text(),log.read_text()):
        assert 'RPCN UDP mapping confirmed' in output and 'duplex UDP passed' in output
        assert 'pre-join search exchange passed' in output
        assert 'duplex stream passed' in output
        print(output)
finally:
    for p in reversed(children):
        if p.poll() is None: p.terminate();p.wait(5)
    work.cleanup()

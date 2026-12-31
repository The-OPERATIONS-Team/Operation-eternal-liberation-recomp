"""Serve invalid RPCN announcements on loopback using a disposable test certificate."""
from pathlib import Path
import os
import socket
import ssl
import struct
import subprocess
import sys
import tempfile

rpcn, probe = map(Path, sys.argv[1:])
dll = Path(os.environ.get('RPCN_TEST_DLL', probe.with_name('rpcn-protobuf.dll')))
with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp)/probe.name
    exe.write_bytes(probe.read_bytes())
    for case, config, error in [
        ('disabled', '[RPCN]\n', None),
        ('missing', '[RPCN]\nHost=127.0.0.1\n', b'unavailable'),
        ('incompatible', '[RPCN]\nHost=127.0.0.1\n', b'rejected'),
    ]:
        if error:
            config += '[GameServer]\nUrl=http://127.0.0.1\n'
        if case == 'incompatible':
            mock = probe.with_name('WRONG_ABI.dll')
            if not mock.exists():
                mock = Path(os.environ['SystemRoot'])/'System32/version.dll'
            (exe.parent/'rpcn-protobuf.dll').write_bytes(mock.read_bytes())
        (exe.parent/'config.ini').write_text(config)
        result = subprocess.run([exe, 'offline'], cwd=temp, capture_output=True, timeout=5,
                                creationflags=subprocess.CREATE_NO_WINDOW)
        assert result.returncode == 0, result.stderr
        if error:
            assert error in result.stderr and result.stderr.count(b'using offline mode') == 1
        else:
            assert b'rpcn-protobuf.dll' not in result.stderr
        print('PASS offline', case)
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.load_cert_chain(rpcn/'cert.pem', rpcn/'key.pem')
bad = 'Invalid or incomplete server announcement'
for name, kind, size, version, limit, error in [
    ('protocol32', 3, 19, 32, 19, 'Expected server protocol 34, received 32'),
    ('future', 3, 19, 99, 19, 'Expected server protocol 34, received 99'),
    ('packet type', 1, 19, 34, 19, bad),
    ('length', 3, 20, 34, 19, bad),
    ('short header', 3, 19, 34, 12, bad),
    ('short version', 3, 19, 34, 17, bad),
]:
    with tempfile.TemporaryDirectory() as temp, socket.socket() as listener:
        listener.bind(('127.0.0.1', 0))
        listener.listen(1)
        listener.settimeout(8)
        directory = Path(temp)
        exe = directory/probe.name
        exe.write_bytes(probe.read_bytes())
        (directory/'rpcn-protobuf.dll').write_bytes(dll.read_bytes())
        (directory/'config.ini').write_text(
            f'[RPCN]\nHost=127.0.0.1\nPort={listener.getsockname()[1]}\nNpId=LocalTest\nPassword=local-only\n')
        with subprocess.Popen([exe, 'reject'], cwd=directory, stderr=subprocess.PIPE,
                              creationflags=subprocess.CREATE_NO_WINDOW) as child:
            try:
                raw, _ = listener.accept()
                raw.settimeout(8)
                with ctx.wrap_socket(raw, server_side=True) as conn:
                    conn.sendall(struct.pack('<BHIQI', kind, 0, size, 0, version)[:limit])
                    if limit == 19:
                        assert not conn.recv(1), 'client sent data before validating server info'
                log = child.communicate(timeout=10)[1].decode(errors='replace')
                assert child.returncode == 0 and error in log, log
            finally:
                if child.poll() is None:
                    child.kill()
        print('PASS', name)

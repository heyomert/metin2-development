#!/usr/bin/env python3
# TEST TOOL ONLY (no runtime code). A-50 source checks for the game -> db framing, run from the repository root:
#   python3 tools/db/check-gd-frames.py [server-src/src of another tree]
# 1. game: no frame header is written apart from its body (DBPacketHeader only inside desc_client.cpp), no raw
#    db_clientdesc->Packet(), no DBPacket with a body size but no data.
# 2. every GD header the game sends has a rule in db/GDFrameRules.h; the rules and the cases of db ProcessPackets are the
#    same set (a header without a rule closes the connection).
# 3. the order the fix relies on: DBPacket drops the whole frame while not connected; PHASE_DBCLIENT empties the buffers
#    before BOOT/SETUP; db checks a frame before dispatching it and closes the peer when the check fails.
# Exit status 1 and one line per finding when anything fails.
import io, os, re, sys

SRC = sys.argv[1] if len(sys.argv) > 1 else 'server-src/src'
findings = []


def read(rel):
    return io.open(os.path.join(SRC, rel), encoding='utf-8', errors='replace').read()


def section(text, start, end, what):
    a = text.find(start)
    if a < 0:
        findings.append('%s: "%s" not found' % (what, start))
        return ''
    b = text.find(end, a + len(start))
    return text[a:b if b >= 0 else len(text)]


def code_lines(text):
    for n, line in enumerate(text.split('\n'), 1):
        stripped = line.strip()
        if stripped.startswith('//'):
            continue
        yield n, line


# 1. game call sites
sent = set()
for root, _, files in os.walk(os.path.join(SRC, 'game')):
    for fn in files:
        if not fn.endswith(('.cpp', '.h')):
            continue
        rel = os.path.relpath(os.path.join(root, fn), SRC).replace('\\', '/')
        for n, line in code_lines(read(rel)):
            if 'DBPacketHeader(' in line and not rel.startswith('game/desc_client.'):
                findings.append('%s:%d: DBPacketHeader outside desc_client (header written apart from its body)' % (rel, n))
            if 'db_clientdesc->Packet(' in line:
                findings.append('%s:%d: raw Packet() on the db connection' % (rel, n))
            m = re.search(r'DBPacket\(\s*GD::([A-Z_]+)\s*,[^,]*,\s*(NULL|nullptr|0)\s*,\s*([^)]+)\)', line)
            if m and m.group(3).strip() not in ('0',):
                findings.append('%s:%d: DBPacket(GD::%s) with a body size and no data' % (rel, n, m.group(1)))
            for h in re.findall(r'DBPacket\(\s*GD::([A-Z_]+)', line):
                sent.add(h)

# 2. rule table vs db switch vs game senders
rules = set(re.findall(r'GD_EXACT\(\s*([A-Z_]+)\s*,', read('db/GDFrameRules.h')))
rules |= set(re.findall(r'case GD::([A-Z_]+)\s*:', read('db/GDFrameRules.h')))
cm = read('db/ClientManager.cpp')
pp = section(cm, 'CClientManager::ProcessPackets(CPeer', 'void CClientManager::AddPeer', 'db/ClientManager.cpp')
cases = set(re.findall(r'case GD::([A-Z_]+)\s*:', pp))
for h in sorted(sent - rules):
    findings.append('game sends GD::%s, no rule in db/GDFrameRules.h' % h)
for h in sorted(cases - rules):
    findings.append('db ProcessPackets handles GD::%s, no rule (would close the connection)' % h)
for h in sorted(rules - cases):
    findings.append('rule for GD::%s, not handled in db ProcessPackets' % h)

# 3. order
dc = read('game/desc_client.cpp')
setup = dc.replace('\r', '')
dbp = section(setup, 'CLIENT_DESC::DBPacket(uint16_t', '\n}\n', 'game/desc_client.cpp')	# void before A-51, bool since
if dbp.find('INVALID_SOCKET') < 0 or dbp.find('INVALID_SOCKET') > dbp.find('DBPacketHeader('):
    findings.append('game/desc_client.cpp: DBPacket writes before its connection check')
ph = section(setup, 'case PHASE_DBCLIENT:', 'case PHASE_P2P:', 'game/desc_client.cpp')
if ph.find('DiscardBeforeDBSetup();') < 0 or ph.find('DiscardBeforeDBSetup();') > ph.find('GD::BOOT'):
    findings.append('game/desc_client.cpp: PHASE_DBCLIENT does not empty the buffers before BOOT/SETUP')
disc = section(setup, 'void CLIENT_DESC::DiscardBeforeDBSetup()', '\n}\n', 'game/desc_client.cpp')
if 'm_outputBuffer.Clear()' not in disc or 'm_inputBuffer.Clear()' not in disc:
    findings.append('game/desc_client.cpp: DiscardBeforeDBSetup does not empty both buffers')
ppn = pp.replace('\r', '')
if ppn.find('CheckHeader(') < 0 or ppn.find('CheckHeader(') > ppn.find('switch (header)'):
    findings.append('db/ClientManager.cpp: frames dispatched before CheckHeader')
if ppn.find('return false;') < 0 or ppn.find('return false;') > ppn.find('switch (header)'):
    findings.append('db/ClientManager.cpp: a failed check does not stop before the dispatch')
if not re.search(r'if \(!ProcessPackets\(peer\)\)\s*RemovePeer\(peer\);', cm.replace('\r', '')):
    findings.append('db/ClientManager.cpp: the peer is not removed when ProcessPackets fails')

for f in findings:
    print('FAIL ' + f)
print('game sends %d GD headers; %d rules; %d db cases; %d finding(s)' % (len(sent), len(rules), len(cases), len(findings)))
sys.exit(1 if findings else 0)

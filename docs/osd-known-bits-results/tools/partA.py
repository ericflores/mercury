#!/usr/bin/env python3
"""Part A: which bits of each DATAC16 control frame a receiver knows before
it decodes it, checked on the frames two Mercury stations exchanged.

Input: the stderr logs of integration sessions run on the scratch build that
prints every DATAC16 frame sent ("OSDM tx seed=SSSS bytes=...") and decoded
("OSDM rx seeded=N bytes=...").  The 16 bytes are the 14 payload bytes and
the CRC16 (sent CRC xor seed).

For every frame a station decoded, the predictor uses only what that station
had at that moment: its own callsign, its own CALL, the frames it sent and
the frames it decoded before.  The frame's TYPE is taken as a hypothesis the
receiver tries (POLL, STATUS, REQ, CALL, ACCEPT, DISCONNECT); bits fixed by
the type are "certain given the type".

Usage: partA.py OUTDIR SESSIONDIR...
"""
import collections
import json
import os
import sys


def crc16(data):
    crc = 0xFFFF
    for b in data:
        x = ((crc >> 8) ^ b) & 0xFF
        x ^= x >> 4
        crc = ((crc << 8) ^ (x << 12) ^ (x << 5) ^ x) & 0xFFFF
    return crc


def bits_of(byts):
    out = []
    for b in byts:
        for k in range(7, -1, -1):
            out.append((b >> k) & 1)
    return out


def classify(b, seeded):
    if seeded:
        t = b[0] >> 6
        return {0: 'POLL', 3: 'POLL', 1: 'REQ', 2: 'STATUS'}[t]
    pt = b[0] >> 5
    if pt == 6:
        return 'ACCEPT' if b[1] & 0x80 else 'CALL'
    if pt == 0 and b[1] == 4:
        return 'DISCONNECT'
    return 'OTHER'


def parse(path):
    ev = []
    for line in open(path, errors='replace'):
        if not line.startswith('OSDM '):
            continue
        f = line.split()
        d = f[1]
        k, v = f[2].split('=')
        hexs = f[3].split('=')[1]
        by = bytes.fromhex(hexs)
        if d == 'tx':
            seed = int(v, 16)
            ev.append(('tx', by[:14], seed != 0, by))
        else:
            ev.append(('rx', by[:14], v == '1', by))
    # the payload decoder and the control decoder can both hand up a frame:
    # drop exact consecutive repeats of a received frame
    out = []
    for e in ev:
        if e[0] == 'rx' and out and out[-1][0] == 'rx' and out[-1][1] == e[1]:
            continue
        out.append(e)
    return out


# ---- bit masks: per frame, three lists of 112 entries --------------------
# cert[i] = 1: certain given the type; pred[i] = 1: predicted (value guess[i])

def setfield(guess, mask, byte, hi, lo, value):
    """bits hi..lo (7..0) of byte, to value"""
    w = hi - lo + 1
    for j in range(w):
        bitpos = hi - j  # bit within byte
        i = byte * 8 + (7 - bitpos)
        guess[i] = (value >> (w - 1 - j)) & 1
        mask[i] = 1


def setbyte(guess, mask, byte, value):
    setfield(guess, mask, byte, 7, 0, value)


def predict(kind, st):
    """st: the receiver's knowledge. Returns guess, cert, pred (112 each)."""
    g = [0] * 112
    cert = [0] * 112
    pred = [0] * 112
    if kind == 'CALL':
        # framer: type CALL2 (110) and minor 3 are what a minor-3 listener
        # accepts; byte 1 bit 7 = 0 (a CALL); bit 0 the encryption offer,
        # reserved, sent 0; bytes 2-3 its own callsign's CRC (LE)
        setfield(g, cert, 0, 7, 5, 6)
        setfield(g, cert, 0, 3, 2, 3)
        setfield(g, pred, 0, 4, 4, 0)            # the caller sends only MFSK: usually not
        setfield(g, pred, 0, 1, 0, st['bw_token'])  # the caller's bandwidth: usually ours
        setfield(g, cert, 1, 7, 7, 0)
        setfield(g, cert, 1, 0, 0, 0)
        c = st['my_crc']
        setbyte(g, cert, 2, c & 0xFF)
        setbyte(g, cert, 3, c >> 8)
        for k in range(10, 14):                  # callsign code ends by byte 9 for <= 7 characters
            setbyte(g, pred, k, 0)
    elif kind == 'ACCEPT':
        call = st['my_call_frame']
        setfield(g, cert, 0, 7, 5, 6)
        setfield(g, cert, 0, 3, 2, 3)
        setfield(g, pred, 0, 4, 4, 0)
        setfield(g, pred, 0, 1, 0, call[0] & 3)
        setbyte(g, cert, 1, 0x80 | (call[1] & 0x7F))
        c = st['my_crc']
        setbyte(g, cert, 2, c & 0xFF)
        setbyte(g, cert, 3, c >> 8)
        setbyte(g, cert, 4, call[2])
        setbyte(g, cert, 5, call[3])
        setfield(g, cert, 8, 7, 4, 0)            # 3 bits zero and the encryption answer (reserved, 0)
        setfield(g, pred, 8, 3, 3, 0)            # control-deaf: usually not
        for k in range(10, 14):
            setbyte(g, cert, k, 0)               # parse_accept drops the frame otherwise
    elif kind == 'DISCONNECT':
        setbyte(g, cert, 0, 0)
        setbyte(g, cert, 1, 4)
        setbyte(g, cert, 2, 0)
        setbyte(g, cert, 3, st['session_id'])
        setbyte(g, cert, 4, 0)
        setbyte(g, cert, 5, 0)
        if st.get('last_snr_raw') is not None:   # snr byte: the last one the peer sent
            setbyte(g, pred, 6, st['last_snr_raw'])
        setbyte(g, cert, 7, 0)
        for k in range(8, 14):
            setbyte(g, pred, k, 0)
    else:
        # carousel control frames.  Base guess: the last frame of this type
        # from the peer; for a first POLL a template (below); else the last
        # frame from the peer, else my own last.
        base = st['last_rx_type'].get(kind)
        steady = base is not None
        if base is None and kind != 'POLL':
            base = st['last_rx_ctl'] or st['last_tx_ctl']
        if base is not None:
            for i, v in enumerate(bits_of(base)):
                g[i] = v
                pred[i] = 1
        if kind == 'POLL' and not steady:
            # first POLL from the peer: a template from what I know
            ref = st['last_rx_ctl'] or st['last_tx_ctl']
            setfield(g, pred, 0, 5, 5, ((ref[0] >> 5) & 1) if st['last_rx_ctl'] else 1)  # has data
            setfield(g, pred, 0, 0, 0, 0)                     # control-deaf: no
            lvl = (st['last_tx_ctl'][1] >> 5) if st['last_tx_ctl'] and (st['last_tx_ctl'][0] >> 6) in (0, 3) else 0
            setfield(g, pred, 1, 7, 5, lvl)                   # the rung: my own ask's
            setfield(g, pred, 1, 4, 1, 1)                     # frames asked: 1
            setfield(g, pred, 2, 7, 4, 0)                     # loss 0
            setfield(g, pred, 2, 3, 0, 0)                     # window base 0 at the start
            if ref is not None:                               # its SNR as the peer reported it, or mine
                setfield(g, pred, 1, 0, 0, ref[1] & 1)
                setfield(g, pred, 11, 7, 5, ref[11] >> 5)
                setfield(g, pred, 11, 1, 0, ref[11] & 3)
                setbyte(g, pred, 13, ref[13] if st['last_rx_ctl'] else 0xF4)
            setfield(g, pred, 11, 4, 2, 0)                    # no handover round
            setbyte(g, pred, 12, 0)
        if kind == 'POLL' and st.get('never_sends'):
            # the need counts and the gap are about MY blocks: with none
            # opened, ever, every block is unseen and there is no gap
            for k in range(3, 10):
                setbyte(g, cert, k, 0xFF)
            setbyte(g, cert, 10, 0xFF)
        elif kind == 'POLL' and not steady:
            for k in range(3, 10):
                setbyte(g, pred, k, 0xFF)
            setbyte(g, pred, 10, 0xFF)
        t = {'POLL': 0, 'REQ': 1, 'STATUS': 2}[kind]
        # a POLL is type 0, or 3 when it says its sender's application has
        # hung up: the type bits are a guess (0); REQ and STATUS are certain
        setfield(g, pred if kind == 'POLL' else cert, 0, 7, 6, t)
        if kind == 'STATUS':
            # send_status: only poll id, hi, snr, ctl_deaf, has_data,
            # unopened and the backlog hint are set; the rest is zero
            setfield(g, cert, 1, 7, 1, 0)
            setbyte(g, cert, 2, 0)
            for k in range(3, 11):
                setbyte(g, cert, k, 0)
            setfield(g, cert, 11, 4, 2, 0)
            setbyte(g, cert, 12, 0)
            if st['last_tx_poll_id'] is not None:  # the poll it answers: my last
                setfield(g, pred, 0, 4, 1, st['last_tx_poll_id'])
        elif kind == 'REQ':
            setbyte(g, cert, 2, 0)
            for k in range(3, 11):
                setbyte(g, cert, k, 0)
            setfield(g, cert, 11, 4, 2, 0)
            setfield(g, cert, 12, 7, 4, 0)
        elif kind == 'POLL':
            if st['last_poll_id_any'] is not None:   # poll ids count up, across both ends
                setfield(g, pred, 0, 4, 1, (st['last_poll_id_any'] + 1) & 15)
            else:
                setfield(g, pred, 0, 4, 1, 0)
        # a cert bit is never also counted as only predicted
    for i in range(112):
        if cert[i]:
            pred[i] = 0
    return g, cert, pred


frames_detail = collections.defaultdict(list)


def analyse(sessions):
    rows = collections.defaultdict(list)
    per_bit = collections.defaultdict(lambda: [[0, 0] for _ in range(112)])  # kind -> [right, predicted]
    examples = collections.defaultdict(list)
    for sdir in sessions:
        logs = {s: parse(os.path.join(sdir, s + '.stderr.log')) for s in 'AB'
                if os.path.exists(os.path.join(sdir, s + '.stderr.log'))}
        calls = {'A': 'TESTA', 'B': 'TESTB'}   # TestMercuryARQTransfer: A calls B
        for me, ev in logs.items():
            # my own state, known to me: have I ever had blocks to send in
            # this session?  (from all my own carousel frames: has data 0,
            # highest block 0xF)
            mine = [b for d, b, sd, _ in ev if d == 'tx' and sd]
            never = bool(mine) and all(((b[0] >> 5) & 1) == 0 and (b[13] >> 4) == 0xF
                                        for b in mine if (b[0] >> 6) in (0, 2, 3))
            st = {'my_crc': crc16(calls[me].encode()), 'bw_token': 2, 'my_call_frame': None,
                  'session_id': None, 'last_rx_type': {}, 'last_rx_ctl': None, 'last_tx_ctl': None,
                  'last_tx_poll_id': None, 'last_snr_raw': None, 'last_poll_id_any': None,
                  'never_sends': never}
            for d, b, seeded, full in ev:
                kind = classify(b, seeded)
                if d == 'tx':
                    if kind == 'CALL':
                        st['my_call_frame'] = b
                        st['session_id'] = b[1] & 0x7F
                    if kind == 'ACCEPT':
                        st['session_id'] = b[1] & 0x7F
                    if seeded:
                        st['last_tx_ctl'] = b
                        if kind == 'POLL':
                            st['last_tx_poll_id'] = (b[0] >> 1) & 15
                            st['last_poll_id_any'] = (b[0] >> 1) & 15
                    continue
                if kind == 'OTHER':
                    continue
                if kind == 'ACCEPT' and st['my_call_frame'] is None:
                    continue
                if kind == 'CALL' and st['session_id'] is None:
                    pass
                g, cert, pred = predict(kind, st)
                truth = bits_of(b)
                nc = sum(cert)
                cert_wrong = sum(1 for i in range(112) if cert[i] and g[i] != truth[i])
                npred = sum(pred)
                pred_right = sum(1 for i in range(112) if pred[i] and g[i] == truth[i])
                if kind == 'POLL':
                    kind2 = 'POLL' if st['last_rx_type'].get('POLL') is not None else 'POLL-first'
                else:
                    kind2 = kind
                rows[kind2].append((nc, cert_wrong, npred, pred_right, sdir, me, b.hex()))
                frames_detail[kind2].append([1 if (cert[i] or pred[i]) and g[i] == truth[i] else 0 for i in range(112)])
                rows['all ' + kind if kind == 'POLL' else '_'].append((nc, cert_wrong, npred, pred_right, sdir, me, b.hex()))
                for i in range(112):
                    if cert[i] or pred[i]:
                        per_bit[kind2][i][1] += 1
                        if g[i] == truth[i]:
                            per_bit[kind2][i][0] += 1
                # update knowledge after the frame
                if kind == 'CALL':
                    st['session_id'] = b[1] & 0x7F
                if seeded:
                    st['last_rx_type'][kind] = b
                    st['last_rx_ctl'] = b
                    if kind == 'POLL':
                        st['last_poll_id_any'] = (b[0] >> 1) & 15
                    snr_code = ((b[11] >> 5) << 3) | ((b[11] & 3) << 1) | (b[1] & 1)
                if kind == 'DISCONNECT':
                    pass
    return rows, per_bit


def main():
    outdir = sys.argv[1]
    sessions = sys.argv[2:]
    rows, per_bit = analyse(sessions)
    lines = []
    lines.append('frames decoded, per type (as the receiver hypothesises it):')
    lines.append('%-11s %5s | %-22s | %-20s | %-26s | %s' % (
        'type', 'n', 'certain bits (wrong)', 'predicted bits', 'predicted right mean min max',
        'known = certain + predicted right: mean min max'))
    summary = {}
    for kind in ['CALL', 'ACCEPT', 'POLL-first', 'POLL', 'all POLL', 'STATUS', 'REQ', 'DISCONNECT']:
        r = rows.get(kind, [])
        if not r:
            lines.append('%-11s %5d' % (kind, 0))
            continue
        nc = [x[0] for x in r]
        cw = sum(x[1] for x in r)
        npd = [x[2] for x in r]
        pr = [x[3] for x in r]
        kn = [x[0] - x[1] + x[3] for x in r]
        lines.append('%-11s %5d | %3d..%3d (wrong %d)    | %3d..%3d             | %6.1f %3d %3d             | %6.1f %3d %3d' % (
            kind, len(r), min(nc), max(nc), cw, min(npd), max(npd), sum(pr) / len(pr), min(pr), max(pr),
            sum(kn) / len(kn), min(kn), max(kn)))
        # bits right in every instance (certain or predicted): a mask a
        # receiver could pin with no miss on this traffic
        pb = per_bit[kind] if kind in per_bit else [[0, 0]] * 112
        always = [1 if pb[i][1] == len(r) and pb[i][0] == pb[i][1] else 0 for i in range(112)]
        summary[kind] = {'n': len(r), 'always_right_bits': sum(always),
                         'mask_hex': bytes(int(''.join(map(str, always[k * 8:k * 8 + 8])), 2)
                                           for k in range(14)).hex()}
    lines.append('')
    lines.append('bits right in every decoded frame of the type (certain + predicted with no miss):')
    for k, v in summary.items():
        lines.append('  %-11s n=%3d  %3d bits  mask %s' % (k, v['n'], v['always_right_bits'], v['mask_hex']))
    lines.append('')
    lines.append('looser fixed masks: bits right in at least a fraction q of the frames of the type, and how many frames get every bit of the mask right:')
    for kind in ['POLL', 'POLL-first', 'STATUS', 'CALL', 'ACCEPT', 'DISCONNECT']:
        fd = frames_detail.get(kind)
        if not fd:
            continue
        for q in (0.95, 0.90):
            acc = [sum(f[i] for f in fd) / len(fd) for i in range(112)]
            mask = [1 if a >= q else 0 for a in acc]
            allright = sum(1 for f in fd if all(f[i] for i in range(112) if mask[i]))
            hexm = bytes(int(''.join(map(str, mask[k * 8:k * 8 + 8])), 2) for k in range(14)).hex()
            lines.append('  %-11s q=%.2f  %3d bits  all right in %d/%d frames  mask %s' % (kind, q, sum(mask), allright, len(fd), hexm))
            summary.setdefault(kind, {})['mask_q%02d' % int(q * 100)] = hexm
    lines.append('')
    lines.append('per-byte accuracy of the predicted/certain bits (right/predicted), POLL:')
    if 'POLL' in per_bit:
        pb = per_bit['POLL']
        for byte in range(14):
            seg = pb[byte * 8:byte * 8 + 8]
            lines.append('  b%-2d ' % byte + ' '.join('%3d/%-3d' % (x[0], x[1]) for x in seg))
    txt = '\n'.join(lines)
    print(txt)
    open(os.path.join(outdir, 'partA_summary.txt'), 'w').write(txt + '\n')
    json.dump(summary, open(os.path.join(outdir, 'partA_masks.json'), 'w'), indent=1)
    with open(os.path.join(outdir, 'partA_frames.tsv'), 'w') as f:
        f.write('type\tcertain\tcertain_wrong\tpredicted\tpredicted_right\tsession\tstation\tbytes\n')
        for kind, r in rows.items():
            for x in r:
                f.write('%s\t%d\t%d\t%d\t%d\t%s\t%s\t%s\n' % (kind, *x))


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Compares Chess Assist's C++ Maia inference with the lc0 reference engine.

Usage: verify_maia_vs_lc0.py <lc0_binary> <maia_policy_dump> <weights.pb.gz> <positions.txt>
positions.txt: one "<fen or startpos> | <uci moves>" per line.
lc0 is run with nodes=1, PolicyTemperature=1 and VerboseMoveStats.

lc0 does not print the exact softmax: it uses an approximate exp (FastExp in
utils/fastmath.h) and stores each prior in 16 bits (Edge::SetP in
search/classic/node.cc). This script applies the same two steps to our raw logits, so
a match at lc0's print resolution (0.01 %) means the network outputs agree. It also
reports how far our exact softmax is from lc0's approximate one.
"""
import re, struct, subprocess, sys
import numpy as np

def fast_exp2(a):
    a = np.float32(a)
    if a < 0:
        if a < -126: return np.float32(0.0)
        e = int(a - np.float32(1))
    else:
        e = int(a)
    out = np.float32(a - np.float32(e))
    out = np.float32(np.float32(1.0) + out * (np.float32(0.6602339) + np.float32(0.33976606) * out))
    tmp = struct.unpack("<i", struct.pack("<f", out))[0]
    tmp = (tmp + ((e << 23) & 0xffffffff)) & 0xffffffff
    if tmp >= 1 << 31: tmp -= 1 << 32
    return np.float32(struct.unpack("<f", struct.pack("<i", tmp))[0])

def fast_exp(a): return fast_exp2(np.float32(1.442695040) * np.float32(a))

def lc0_stored_p(p):
    tmp = struct.unpack("<i", struct.pack("<f", np.float32(p)))[0] + ((1 << 11) - (3 << 28))
    stored = 0 if tmp < 0 else (tmp >> 12) & 0xffff
    return struct.unpack("<f", struct.pack("<I", (stored << 12) | (3 << 28)))[0]

def lc0_display(logits):
    m = max(logits.values())
    vals = {k: fast_exp(np.float32(v) - np.float32(m)) for k, v in logits.items()}
    total = np.float32(0)
    for v in vals.values(): total = np.float32(total + v)
    scale = np.float32(1) / total
    return {k: lc0_stored_p(np.float32(v * scale)) * 100.0 for k, v in vals.items()}

lc0, dump, weights, positions_file = sys.argv[1:5]
positions = [l.strip() for l in open(positions_file) if l.strip() and not l.startswith('#')]

def lc0_policy(fen, moves):
    pos = "position startpos" if fen == "startpos" else f"position fen {fen}"
    if moves: pos += " moves " + moves
    script = f"uci\nsetoption name VerboseMoveStats value true\nsetoption name PolicyTemperature value 1.0\n" \
             f"isready\n{pos}\ngo nodes 1\n"
    p = subprocess.Popen([lc0, f"--weights={weights}", "--backend=blas", "--threads=1"],
                         stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    p.stdin.write(script); p.stdin.flush()
    policy, value = {}, None
    for line in p.stdout:
        m = re.match(r"info string (\S+)\s+\((\d+)\s*\).*\(P:\s*([\d.]+)%\)", line)
        if m: policy[m.group(1)] = (int(m.group(2)), float(m.group(3)))
        m = re.match(r"info string node .*\(V:\s*(-?[\d.]+)\)", line)
        if m: value = float(m.group(1))
        if line.startswith("bestmove"): break
    p.stdin.write("quit\n"); p.stdin.flush(); p.wait()
    return policy, value

out = subprocess.run([dump, weights], input="\n".join(positions) + "\n", capture_output=True, text=True, check=True).stdout
ours, cur = [], None
for line in out.splitlines():
    if line.startswith("position"):
        cur = {"moves": {}}; ours.append(cur)
    elif line.startswith("wdl"):
        w, d, l = map(float, line.split()[1:]); cur["v"] = w - l
    elif line.startswith("error"):
        sys.exit(line)
    else:
        uci, idx, pct, logit = line.split(); cur["moves"][uci] = (int(idx), float(pct), float(logit))

worst_p = worst_exact = worst_v = 0.0; failures = 0
for spec, mine in zip(positions, ours):
    fen, _, moves = spec.partition("|")
    ref, ref_v = lc0_policy(fen.strip(), moves.strip())
    by_index = {idx: (uci, pct, logit) for uci, (idx, pct, logit) in mine["moves"].items()}
    if sorted(r[0] for r in ref.values()) != sorted(by_index):
        print("POLICY INDEX SET MISMATCH", spec); failures += 1; continue
    emulated = lc0_display({idx: logit for idx, (_, _, logit) in by_index.items()})
    for lc0_name, (ridx, rp) in ref.items():
        uci, exact, _ = by_index[ridx]
        diff = abs(rp - emulated[ridx])
        worst_p = max(worst_p, diff)
        worst_exact = max(worst_exact, abs(rp - exact))
        if diff > 0.0051:
            print(f"MISMATCH {spec}: {uci} (lc0 {lc0_name}, idx {ridx}) lc0 P {rp:.2f}% | emulated {emulated[ridx]:.4f}%")
            failures += 1
    worst_v = max(worst_v, abs(ref_v - mine["v"]))
    if abs(ref_v - mine["v"]) > 0.00051:
        print(f"VALUE MISMATCH {spec}: lc0 {ref_v} ours {mine['v']:.5f}"); failures += 1
print(f"{len(positions)} positions, {sum(len(o['moves']) for o in ours)} moves compared; "
      f"max |dP| vs lc0-emulated softmax {worst_p:.4f} pp (print resolution 0.005), "
      f"max |dP| exact softmax vs lc0 display {worst_exact:.4f} pp, max |dV| {worst_v:.5f}; {failures} mismatches")
sys.exit(1 if failures else 0)

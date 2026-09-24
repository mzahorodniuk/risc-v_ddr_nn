#!/usr/bin/env python3
"""Export whole rides of the predictive-maintenance dataset into a binary blob
for sw/SoC/examples/ae_ride, together with the expected score of every window.

The blob is loaded into DDR3 by GDB (`restore <blob> binary 0x10100000`) and the
device walks all windows of all rides in place, at any hop, comparing each score
against the expected one computed here.

Expected scores come from the Python reference in ~/maintenance_prediction, not
from a host build of the C kernel: build() gives the quantized network exactly
as scripts/export_weights_c.py exported it into weights_i12.h (checked below),
and each window is scored with the reference's own slicing
(get_window_slices_from_sample), fixed-point features (fixed_features) and
bit-exact integer forward pass (int_forward). Run it with the reference venv:

    ~/maintenance_prediction/.venv/bin/python sw/host/ae_ride_export.py --hop 10

Blob layout, all little-endian:

    u32 magic 'RIDE' (0x45444952)
    u32 version (1)
    u32 hop
    u32 window (208)
    u32 n_rides
    u32 n_windows (total over all rides)
    u32 scores_offset  (bytes from the start of the blob, 4-byte aligned)
    u32 reserved (0)
    n_rides x { u32 sample_offset (samples from the start of the sample area),
                u32 n_samples, u32 label (0 healthy, 1 faulty), u32 ride }
    samples: int16 [total_samples][3], Q2.14, rides back to back
    padding to 4 bytes
    scores: int32 [n_windows], window order = ride order, then window start
"""

import argparse
import os
import re
import struct
import sys

import numpy as np

WINDOW = 208
MAGIC = 0x45444952  # 'RIDE'
VERSION = 1
HEADER_WORDS = 8
RIDE_WORDS = 4
DATASETS = [(0, "data/FHI.npz"), (1, "data/FHI-BREAK.npz")]


def c_array(text, name):
    """Integer contents of `static const <type> <name>[...] = { ... };`."""
    m = re.search(r"\b%s\[[^\]]*\]\s*=\s*\{([^}]*)\}" % re.escape(name), text)
    if not m:
        raise SystemExit("%s not found in weights header" % name)
    return np.array([int(v) for v in m.group(1).replace("\n", " ").split(",") if v.strip()],
                    dtype=np.int64)


def check_against_header(L, scales, header_path, in_scale_recip):
    """The device runs weights_i12.h; make sure build() reproduces it exactly,
    otherwise the expected scores would be for a different network."""
    text = open(header_path).read()
    m = re.search(r"#define\s+AE_IN_SCALE_RECIP_Q30\s+(-?\d+)", text)
    if int(m.group(1)) != in_scale_recip(scales):
        raise SystemExit("AE_IN_SCALE_RECIP_Q30 differs from build()")
    for i, lay in enumerate(L):
        for key, name in (("wc", "ae_qw%d" % i), ("bias_acc", "ae_qb%d" % i), ("mul", "ae_qm%d" % i)):
            if not np.array_equal(np.asarray(lay[key]).reshape(-1), c_array(text, name)):
                raise SystemExit("%s differs between build() and %s" % (name, header_path))


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser()
    ap.add_argument("--hop", type=int, default=10)
    ap.add_argument("--ref", default=os.path.expanduser("~/maintenance_prediction"),
                    help="Python reference repository")
    ap.add_argument("--header", default=os.path.join(here, "../SoC/examples/ae_common/weights_i12.h"),
                    help="weights header the device is built with")
    ap.add_argument("--rides", type=int, default=10, help="rides per dataset (1..10)")
    ap.add_argument("--out", default=None, help="output blob (default ride_hop<hop>.bin)")
    args = ap.parse_args()

    header_path = os.path.abspath(args.header)
    out_path = os.path.abspath(args.out or "ride_hop%d.bin" % args.hop)

    # The reference uses paths relative to its repository root
    os.chdir(args.ref)
    sys.path.insert(0, args.ref)
    from lib.utils import get_indexed_sample_from_data, get_window_slices_from_sample
    from lib.fixed_features import fixed_features, to_fixed
    from scripts.export_weights_c import build, int_forward, in_scale_recip

    _, _, _, L, scales, _, _, _ = build()
    check_against_header(L, scales, header_path, in_scale_recip)
    print("network from build() matches %s" % header_path)

    rides, samples, scores = [], [], []
    offset = 0
    for label, npz in DATASETS:
        for n in range(1, args.rides + 1):
            raw = get_indexed_sample_from_data(npz, n)
            q = to_fixed(raw).astype(np.int16)
            windows = get_window_slices_from_sample(raw, WINDOW, args.hop)
            feats = np.stack([fixed_features(to_fixed(w)) for w in windows]).astype(np.int64)
            recon, _ = int_forward(feats, L, scales)
            sc = np.abs(recon - feats).sum(1)
            rides.append((offset, len(q), label, n))
            samples.append(q)
            scores.append(sc)
            offset += len(q)
            print("%s ride %2d: %6d samples, %5d windows" % (npz, n, len(q), len(windows)))

    all_samples = np.concatenate(samples).astype("<i2")
    all_scores = np.concatenate(scores)
    if all_scores.max() > 2**31 - 1:
        raise SystemExit("score does not fit int32")

    head_bytes = 4 * (HEADER_WORDS + RIDE_WORDS * len(rides))
    sample_bytes = all_samples.nbytes
    scores_offset = head_bytes + sample_bytes + (-(head_bytes + sample_bytes) % 4)

    with open(out_path, "wb") as f:
        f.write(struct.pack("<8I", MAGIC, VERSION, args.hop, WINDOW, len(rides),
                            len(all_scores), scores_offset, 0))
        for r in rides:
            f.write(struct.pack("<4I", *r))
        f.write(all_samples.tobytes())
        f.write(b"\0" * (scores_offset - head_bytes - sample_bytes))
        f.write(all_scores.astype("<i4").tobytes())

    print("hop %d: %d rides, %d samples, %d windows -> %s (%d bytes)"
          % (args.hop, len(rides), len(all_samples), len(all_scores), out_path,
             os.path.getsize(out_path)))


if __name__ == "__main__":
    main()

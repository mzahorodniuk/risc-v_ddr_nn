#!/usr/bin/env python3
"""Pack whole rides into one blob for sw/SoC/examples/ae_ride.

GDB loads the blob into DDR at 0x10100000; the device cuts the windows itself.

Usage:
    ~/.venvs/ml/bin/python sw/host/ae_ride_blob.py --hop 104 \
        [--rides 10] [--out FILE]

Input:  FHI rides 1-10 (healthy), FHI-BREAK rides 1-10 (faulty), raw Q2.14 samples
Output: ride_hop<hop>.bin (default), little-endian:
    header    8 x u32: magic 'RIDE' (0x45444952), version (1), hop, window (208),
              n_rides, n_windows (all rides), 0 (unused), 0 (reserved)
    per ride  4 x u32: sample_offset, n_samples, label (0 healthy, 1 faulty), ride
    samples   int16 [total_samples][3], rides back to back
"""

import argparse
import os
import struct
import sys

import numpy as np

WINDOW = 208
MAGIC = 0x45444952  # 'RIDE'
VERSION = 1
DATASETS = [(0, "data/FHI.npz"), (1, "data/FHI-BREAK.npz")]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--hop", type=int, default=104)
    ap.add_argument("--ref", default=os.path.expanduser("~/maintenance_prediction"),
                    help="Python reference repository")
    ap.add_argument("--rides", type=int, default=10, help="rides per dataset (1..10)")
    ap.add_argument("--out", default=None, help="output blob (default ride_hop<hop>.bin)")
    args = ap.parse_args()

    out_path = os.path.abspath(args.out or "ride_hop%d.bin" % args.hop)

    # The reference uses paths relative to its repository root
    os.chdir(args.ref)
    sys.path.insert(0, args.ref)
    from lib.utils import get_indexed_sample_from_data, get_window_slices_from_sample
    from lib.fixed_features import to_fixed

    rides, samples = [], []
    n_windows = 0
    offset = 0
    for label, npz in DATASETS:
        for n in range(1, args.rides + 1):
            raw = get_indexed_sample_from_data(npz, n)
            q = to_fixed(raw).astype(np.int16)
            windows = get_window_slices_from_sample(raw, WINDOW, args.hop)
            rides.append((offset, len(q), label, n))
            samples.append(q)
            n_windows += len(windows)
            offset += len(q)
            print("%s ride %2d: %6d samples, %5d windows" % (npz, n, len(q), len(windows)))

    all_samples = np.concatenate(samples).astype("<i2")

    with open(out_path, "wb") as f:
        f.write(struct.pack("<8I", MAGIC, VERSION, args.hop, WINDOW, len(rides),
                            n_windows, 0, 0))
        for r in rides:
            f.write(struct.pack("<4I", *r))
        f.write(all_samples.tobytes())

    print("hop %d: %d rides, %d samples, %d windows -> %s (%d bytes)"
          % (args.hop, len(rides), len(all_samples), n_windows, out_path,
             os.path.getsize(out_path)))


if __name__ == "__main__":
    main()

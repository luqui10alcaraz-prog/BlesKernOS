#!/usr/bin/env python3
"""Check for the fixture tone in the first channel of a QEMU PCM capture."""
import argparse
from array import array
from hashlib import file_digest
import json
from math import isfinite
from pathlib import Path
import sys
import wave


def analyze(path, frequency, last_seconds=None):
    with wave.open(str(path)) as audio:
        channels = audio.getnchannels()
        width = audio.getsampwidth()
        rate = audio.getframerate()
        frames = audio.getnframes()
        if width != 2:
            raise ValueError("expected 16-bit PCM")
        start_frame = max(0, frames - round(last_seconds * rate)) if last_seconds is not None else 0
        audio.setpos(start_frame)
        samples = array('h', audio.readframes(frames - start_frame))
    if sys.byteorder != 'little':
        samples.byteswap()
    samples = samples[::channels]
    expected_period = rate / frequency
    runs = []
    last_crossing = run_start = None
    cycles = amplitude = 0
    previous = 0

    def complete_run():
        if cycles >= 5:
            runs.append({'start_seconds': round((start_frame + run_start) / rate, 4), 'cycles': cycles,
                         'frequency_hz': round(rate * cycles / (last_crossing - run_start), 2)})

    for index, value in enumerate(samples):
        if previous <= 0 < value:
            if (last_crossing is not None and amplitude >= 1024
                    and abs(index - last_crossing - expected_period) <= 1):
                if cycles == 0:
                    run_start = last_crossing
                cycles += 1
            else:
                complete_run()
                cycles = 0
            last_crossing = index
            amplitude = 0
        if abs(value) > amplitude:
            amplitude = abs(value)
        previous = value
    complete_run()

    longest_run = max((run['cycles'] for run in runs), default=0)
    gaps = [following['start_seconds'] - prior['start_seconds'] - prior['cycles'] / prior['frequency_hz']
            for prior, following in zip(runs, runs[1:])]
    with path.open('rb') as stream:
        digest = file_digest(stream, 'sha256').hexdigest()
    return {'capture': str(path), 'sha256': digest, 'channels': channels, 'sample_width': width,
            'sample_rate': rate, 'frames': frames, 'duration_seconds': round(frames / rate, 3),
            'analyzed_from_seconds': round(start_frame / rate, 3),
            'target_hz': frequency, 'tone_runs': runs, 'detected_cycles': sum(run['cycles'] for run in runs),
            'longest_detected_run_cycles': longest_run,
            'longest_gap_between_detected_runs_seconds': round(max(gaps), 4) if gaps else None,
            'method': 'First PCM channel, at least five consecutive periods between rising crossings '
                      'within one sample of the target period, with local amplitude at least 1024.'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture', type=Path)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--frequency', type=float, default=441.0)
    parser.add_argument('--minimum-cycles', type=int, default=100)
    parser.add_argument('--last-seconds', type=float, help='limit the gate to the end of the capture')
    args = parser.parse_args()
    if not isfinite(args.frequency) or args.frequency <= 0 or args.minimum_cycles < 1:
        parser.error('frequency and minimum cycle count must be positive')
    if args.last_seconds is not None and (not isfinite(args.last_seconds) or args.last_seconds <= 0):
        parser.error('last seconds must be positive')
    result = analyze(args.capture, args.frequency, args.last_seconds)
    args.out.write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    if result['detected_cycles'] < args.minimum_cycles:
        raise SystemExit(f"only {result['detected_cycles']} cycles identified")


if __name__ == '__main__':
    main()

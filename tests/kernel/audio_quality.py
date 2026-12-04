#!/usr/bin/env python3
"""Generate and assess the shared AC97 quality stimulus (requires NumPy)."""
import argparse
import json
from pathlib import Path
import wave

import numpy as np


def stimulus(path, rate, channels, width):
    t = np.arange(4 * rate) / rate
    signal = np.stack((14000 * np.sin(2 * np.pi * 440 * t),
                       10000 * np.sin(2 * np.pi * 1000 * t)), axis=1)[:, :channels]
    signal[t >= 3.75] = 0
    data = np.rint(signal).astype('<i2') if width == 2 else np.rint(signal / 256 + 128).astype('u1')
    with wave.open(str(path), 'wb') as out:
        out.setparams((channels, width, rate, 0, 'NONE', 'not compressed'))
        out.writeframes(data.tobytes())


def analyze(path, seconds, mono=False, start_after=0):
    with wave.open(str(path), 'rb') as source:
        rate, channels = source.getframerate(), source.getnchannels()
        if source.getsampwidth() != 2 or channels != 2:
            raise ValueError('Expected stereo S16 QEMU capture')
        samples = np.frombuffer(source.readframes(source.getnframes()), dtype='<i2').reshape(-1, channels)
    window = rate // 100
    usable = len(samples) // window
    if not usable:
        raise ValueError('Capture shorter than the analysis window')
    blocks = samples[:usable * window].reshape(usable, window, channels)
    t = np.arange(window) / rate
    frequencies = [440 * i for i in range(1, 6)] + [1000 * i for i in range(1, 6)]
    angles = 2 * np.pi * t[:, None] * frequencies
    design = np.column_stack((np.sin(angles), np.cos(angles), np.ones(window)))
    coefficients = np.einsum('kw,bwc->bkc', np.linalg.pinv(design), blocks)
    tones = coefficients[:, :-1].reshape(-1, 2, len(frequencies), channels)
    complex_amplitude = tones[:, 0] + 1j * tones[:, 1]
    amplitude = abs(complex_amplitude)
    right_tone = 0 if mono else 5
    signal = amplitude[:, (0, right_tone), (0, 1)]
    # Boot sounds can include one of the frequencies. Require both target
    # channels and two adjacent windows to identify the stimulus.
    above = np.min(signal, axis=1) > 256
    above[:round(start_after * rate / window)] = False
    detected = np.flatnonzero(above[:-1] & above[1:])
    if not len(detected):
        return {'sample_rate': rate, 'captured_seconds': len(samples) / rate,
                'pass': False, 'reason': 'expected tones absent'}
    first = int(detected[0])
    last_tone = int(detected[-1]) + 2
    expected_windows = round(seconds * rate / window)
    last = min(usable, max(last_tone, first + expected_windows))
    block_times = (np.arange(first, last) - first) * window / rate
    cycle = np.mod(block_times, 4)
    # Keep two windows of margin around the transitions to silence.
    expected_signal = (cycle > 0.02) & (cycle < 3.73)
    expected_silence = (cycle > 3.80) & (cycle < 3.95)
    peak = signal[first:last]
    reference = np.maximum(np.percentile(peak, 90, axis=0), 1)
    solid = np.all(peak > reference * 0.75, axis=1)
    valid = expected_signal & solid
    pairs = valid[1:] & valid[:-1]
    phase = complex_amplitude[first:last, (0, right_tone), (0, 1)]
    expected_hz = np.array([440, 440 if mono else 1000])
    phase_step = np.angle(phase[1:] * phase[:-1].conj() *
                          np.exp(-2j * np.pi * expected_hz * window / rate))
    phase_jumps = np.any(abs(phase_step) > 0.20, axis=1) & pairs
    harmonic_right = slice(1, 5) if mono else slice(6, 10)
    harmonic_energy = np.stack(((amplitude[first:last, 1:5, 0] ** 2).sum(axis=1),
                                (amplitude[first:last, harmonic_right, 1] ** 2).sum(axis=1)), axis=1)
    thd = np.median(np.sqrt(harmonic_energy[valid]) / peak[valid], axis=0) if np.any(valid) else [None, None]
    stereo_leak = None if mono or not np.any(valid) else np.median(
        amplitude[first:last, (5, 0), (0, 1)][valid] / peak[valid], axis=0).tolist()
    silence = blocks[first:last][expected_silence].astype(np.float32)
    silence_rms = float(np.sqrt(np.mean(silence ** 2))) if silence.size else None
    signal_dropouts = int(np.count_nonzero(expected_signal & ~solid))
    jumps = int(np.count_nonzero(phase_jumps))
    duration = (last_tone - first) * window / rate
    assessment = samples[first * window:last_tone * window]
    zero = np.all(assessment == 0, axis=1)
    edges = np.flatnonzero(np.diff(np.r_[False, zero, False]))
    zero_seconds = (edges[1::2] - edges[::2]) / rate
    extra_zero = zero_seconds[(zero_seconds >= 0.01) & (abs(zero_seconds - 0.25) > 0.02)]
    result = {'sample_rate': rate, 'captured_seconds': len(samples) / rate,
              'first_tone_seconds': first * window / rate, 'tone_span_seconds': duration,
              'expected_seconds_including_silence': seconds, 'peak_fitted_s16': reference.tolist(),
              'frequency_hz': (expected_hz + np.median(phase_step[pairs], axis=0) *
                               rate / (2 * np.pi * window)).tolist() if np.any(pairs) else None,
              'harmonic_distortion_ratio': list(thd), 'cross_channel_tone_ratio': stereo_leak,
              'expected_silence_rms_s16': silence_rms, 'dropout_windows_10ms': signal_dropouts,
              'extra_digital_silence_runs_10ms': int(len(extra_zero)),
              'extra_digital_silence_seconds': float(extra_zero.sum()),
              'phase_jumps_between_windows': jumps,
              'clipped_samples': int(np.count_nonzero((assessment == -32768) | (assessment == 32767)))}
    result['pass'] = bool(abs((last_tone - first) - expected_windows) <= 32 and
                          np.all(reference > 256) and signal_dropouts <= 4 and jumps <= 4 and
                          silence_rms is not None and silence_rms <= 64 and
                          result['clipped_samples'] == 0 and
                          all(value is not None and value < 0.03 for value in thd) and
                          (mono or (stereo_leak is not None and max(stereo_leak) < 0.03)))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_subparsers(dest='mode', required=True)
    generate = modes.add_parser('generate')
    generate.add_argument('wav', type=Path)
    generate.add_argument('--rate', type=int, choices=(22050, 44100, 48000), default=44100)
    generate.add_argument('--channels', type=int, choices=(1, 2), default=2)
    generate.add_argument('--width', type=int, choices=(1, 2), default=2)
    report = modes.add_parser('analyze')
    report.add_argument('wav', type=Path)
    report.add_argument('--seconds', type=float, default=64)
    report.add_argument('--mono', action='store_true')
    report.add_argument('--start-after', type=float, default=0,
                        help='ignore early capture activity such as the boot sound')
    report.add_argument('--output', type=Path)
    args = parser.parse_args()
    if args.mode == 'generate':
        stimulus(args.wav, args.rate, args.channels, args.width)
    else:
        result = analyze(args.wav, args.seconds, args.mono, args.start_after)
        content = json.dumps(result, indent=2) + '\n'
        if args.output:
            args.output.write_text(content, encoding='utf-8')
        print(content, end='')
        raise SystemExit(0 if result['pass'] else 1)


if __name__ == '__main__':
    main()

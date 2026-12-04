#!/usr/bin/env python3
import tempfile
import unittest
import wave
from pathlib import Path

import numpy as np
from audio_quality import analyze, stimulus


class QualityTest(unittest.TestCase):
    def test_reference_mono_leak_and_interruption(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'fixture.wav'
            stimulus(path, 44100, 2, 2)
            with wave.open(str(path), 'rb') as wav:
                params = wav.getparams()
                samples = np.frombuffer(wav.readframes(wav.getnframes()), dtype='<i2').reshape(-1, 2)
            self.assertTrue(analyze(path, 4)['pass'])

            def measure(samples):
                with wave.open(str(path), 'wb') as wav:
                    wav.setparams(params)
                    wav.writeframes(samples.astype('<i2').tobytes())
                return analyze(path, 4)

            mono = samples.astype(np.int32).mean(axis=1)
            result = measure(np.stack((mono, mono), axis=1))
            self.assertFalse(result['pass'])
            self.assertGreater(max(result['cross_channel_tone_ratio']), 1)

            interrupted = samples.copy()
            interrupted[44100:44100 + 4410] = 0
            result = measure(interrupted)
            self.assertFalse(result['pass'])
            self.assertEqual(result['dropout_windows_10ms'], 10)
            self.assertEqual(result['extra_digital_silence_runs_10ms'], 1)


if __name__ == '__main__':
    unittest.main()

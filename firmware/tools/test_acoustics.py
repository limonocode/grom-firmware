"""Prove the metrics on synthetic signals. Physical AEC is a separate bench test."""
from math import sin
import unittest
from acoustics import metrics


class TestAcoustics(unittest.TestCase):
    def test_speaker(self):
        ref = [int(5000*sin(i/4)) for i in range(16000)]
        mic = [value//2 for value in ref]
        result = metrics(mic, ref, [value//10 for value in mic])
        self.assertAlmostEqual(result["attenuation_db"], 20, places=1)
        self.assertGreater(result["mic_reference"], 0.99)

    def test_near_speech(self):
        user = [int(3000*sin(i/6)) for i in range(16000)]
        result = metrics(user, [0]*len(user), user)
        self.assertAlmostEqual(result["attenuation_db"], 0)
        self.assertIsNone(result["mic_reference"])

    def test_double_talk(self):
        ref = [int(4000*sin(i/4)) for i in range(16000)]
        user = [int(3000*sin(i/6)) for i in range(16000)]
        result = metrics([a+b for a,b in zip(user,ref)],ref,user)
        self.assertGreater(result["mic_reference"], 0.75)
        self.assertLess(abs(result["out_reference"]), 0.01)
        self.assertGreater(result["out_dbfs"], -30)


if __name__ == "__main__":
    unittest.main()

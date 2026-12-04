#!/usr/bin/env python3
"""Validate the native-report comparison refuses cheaper/incompatible work."""
from importlib.util import module_from_spec, spec_from_file_location
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = spec_from_file_location("analyzer", ROOT / "tools/analyze_c600_perf.py")
analyzer = module_from_spec(spec)
spec.loader.exec_module(analyzer)


def fixture():
    return """BlesKernOS 0.10 - Informe de rendimiento
[BENCHMARK V2 - MEDICIONES]
Reloj: ACPI PM
Driver: ati_m3_viewport3
Version: 2
PIT Hz: 100
Ancho: 1400
Alto: 1050
Bpp: 32
GFX capabilities: 48071
Caso: Presentar pantalla completa
Estado: OK
Nota: Relleno+presentacion+flush/fence
flags: 1
bytes/operacion: 5880000
operaciones/lote: 1
calentamientos: 2
muestras: 3
errores: 0
min_us: 1000
mediana_us: 2000
p95_us: 4000
p99_us: 4000
max_us: 4000
raw_us: 1000,2000,4000
Caso: Scheduler yield
Estado: OK
flags: 2
bytes/operacion: 0
operaciones/lote: 2
calentamientos: 2
muestras: 3
errores: 0
min_us: 10
mediana_us: 20
p95_us: 40
p99_us: 40
max_us: 40
raw_us: 20,40,80
[TRAZA POR MUESTRA V1]
TSC MHz traza: 1001
Pitch scanout bytes: 5600
caso,muestra,LBA,sectores,fase,llamadas,us,unidades,polls,timeouts
0,0,0,0,present_total,1,500,0,0,0
0,0,0,0,RAM_VRAM_16_32,1050,200,5880000,0,0
0,0,0,0,BitBlt_envio,9,10,5880000,0,0
0,1,0,0,present_total,1,1500,0,0,0
0,1,0,0,RAM_VRAM_16_32,1050,400,5880000,0,0
0,2,0,0,present_total,1,3500,0,0,0
0,2,0,0,RAM_VRAM_16_32,1050,600,5880000,0,0
[GUI ANIMADA - MONITOR INVALIDADO CADA 20ms]
Estado: OK
Ventana temporal ms: 3000
GUI FPS: 10
Composicion promedio us: 13000
Presentacion promedio us: 37000
Intervalos callbacks ms (resolucion PIT, max 128): 80,90,150
[FIN BENCHMARK V2]
"""


class Analysis(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.path = Path(self.temp.name) / "report.txt"

    def tearDown(self):
        self.temp.cleanup()

    def parse(self, value=None, encoding="utf-8"):
        self.path.write_text(value if value is not None else fixture(), encoding=encoding)
        return analyzer.parse_report(self.path)

    def test_batch_normalization_and_inclusive_phases(self):
        report = self.parse()
        full, scheduler = report["cases"]
        self.assertEqual(full["operation_us"]["median"], 2000)
        self.assertEqual(scheduler["operation_us"]["median"], 20)
        self.assertEqual(scheduler["raw_batch_us"]["median"], 40)
        self.assertEqual(full["workload_fps_ceiling_p95"], 250)
        phases = full["phases_inclusive_tsc"]
        self.assertEqual(phases["RAM_VRAM_16_32"]["MB_s_during_phase"], 14700)
        self.assertIsNone(phases["BitBlt_envio"]["MB_s_during_phase"])
        self.assertEqual(phases["RAM_VRAM_16_32"]["calls"]["median"], 1050)
        self.assertEqual(report["one_full_frame_transfer_MB_s_for_fps"]["30"], 176.4)

    def test_exact_self_comparison(self):
        result = analyzer.compare(self.parse(), self.parse())
        self.assertTrue(result["same_profile_and_instrumentation"])
        for case in result["cases"]:
            self.assertEqual(case["latency_change_percent"], {"median": 0, "p95": 0})

    def test_new_driver_is_reported(self):
        before = self.parse()
        result = analyzer.compare(before, self.parse(fixture().replace("ati_m3_viewport3", "ati_m3_candidate")))
        self.assertEqual(result["after_driver"], "ati_m3_candidate")
        self.assertIn("Driver", result["reported_driver_or_capability_changes"])

    def test_expected_capability_change_and_callback_distribution(self):
        before = self.parse()
        result = analyzer.compare(before, self.parse(fixture().replace("GFX capabilities: 48071", "GFX capabilities: 40071")))
        self.assertIn("GFX capabilities", result["reported_driver_or_capability_changes"])
        self.assertEqual(before["gui"]["callback_intervals_ms_PIT_resolution"]["median"], 90)

    def test_reject_resolution_or_depth_or_clock_or_instrumentation(self):
        before = self.parse()
        for old, new in (("Ancho: 1400", "Ancho: 800"), ("Bpp: 32", "Bpp: 16"),
                         ("Reloj: ACPI PM", "Reloj: PIT"), ("PIT Hz: 100", "PIT Hz: 1000"),
                         ("Version: 2", "Version: 3"),
                         ("TRAZA POR MUESTRA V1", "TRAZA POR MUESTRA V2")):
            with self.subTest(new=new), self.assertRaisesRegex(ValueError, "incomparable"):
                analyzer.compare(before, self.parse(fixture().replace(old, new)))

    def test_reject_reduced_workload_and_duplicate_cases(self):
        before = self.parse()
        with self.assertRaisesRegex(ValueError, "changed workload"):
            analyzer.compare(before, self.parse(fixture().replace("bytes/operacion: 5880000", "bytes/operacion: 1000")))
        with self.assertRaisesRegex(ValueError, "duplicate case"):
            analyzer.compare(before, self.parse(fixture().replace("Caso: Scheduler yield", "Caso: Presentar pantalla completa")))

    def test_reject_truncated_or_inconsistent_samples(self):
        for text in (fixture().replace("1000,2000,4000", "1000,2000"),
                     fixture().replace("mediana_us: 2000", "mediana_us: 10"),
                     fixture().replace("[FIN BENCHMARK V2]", ""),
                     fixture().replace("0,2,0,0,present_total", "0,8,0,0,present_total")):
            with self.assertRaises(ValueError):
                self.parse(text)

    def test_utf16_and_markdown(self):
        report = self.parse(encoding="utf-16")
        self.assertEqual(report["benchmark"]["Ancho"], 1400)
        markdown = analyzer.markdown(report)
        self.assertIn("Isolated workload", markdown)
        self.assertIn("Do not add overlapping inclusive phases", markdown)

    def test_zero_lateness_has_no_invented_percentage(self):
        report = self.parse()
        scheduler = report["cases"][1]
        scheduler["operation_us"] = dict.fromkeys(scheduler["operation_us"], 0)
        result = analyzer.compare(report, report)
        self.assertEqual(result["cases"][1]["latency_change_percent"], {"median": None, "p95": None})


if __name__ == "__main__":
    unittest.main()

using System;
using System.Drawing;
using System.IO;
using System.Text;
using System.Windows.Forms;

namespace BlesReader {
static class Program {
    static void Report(string path, string text) {
        if (path.StartsWith(@"\\.\") || path.StartsWith(@"\\?\")) throw new IOException("Destino inválido.");
        using (FileStream f = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None))
        using (StreamWriter w = new StreamWriter(f, new UTF8Encoding(false))) w.Write(text);
    }
    [STAThread]
    static int Main(string[] args) {
        bool cli = args.Length > 0 && (args[0] == "/list" || args[0] == "/extract" || args[0] == "/devices" || args[0] == "/devices-native");
        try {
            if (args.Length == 2 && (args[0] == "/devices" || args[0] == "/devices-native")) {
                DeviceCatalog devices = DeviceCatalog.Scan(args[0] == "/devices");
                StringBuilder report = new StringBuilder();
                report.AppendLine("Dispositivo\tModelo\tInterfaz\tBytes");
                foreach (DeviceInfo d in devices.Devices)
                    report.AppendLine(d.Path + "\t" + d.Model + "\t" + d.Interface + "\t" + d.Size);
                if (devices.Warning.Length > 0) report.AppendLine("AVISO: " + devices.Warning);
                Report(args[1], report.ToString()); return 0;
            }
            if (cli) {
                if (args[0] != "/list" && args[0] != "/extract") return 2;
                if ((args[0] == "/list" && args.Length != 3) || (args[0] == "/extract" && args.Length != 4)) return 2;
                using (Source source = new Source(args[1])) {
                    var volumes = Volume.Discover(source);
                    if (args[0] == "/extract") {
                        if (volumes.Count != 1) throw new IOException("Hay varios volúmenes; elegí uno en la interfaz.");
                        volumes[0].Export(volumes[0].Find(args[2]), args[3]);
                    } else {
                        StringBuilder report = new StringBuilder();
                        foreach (Volume v in volumes) {
                            report.AppendLine(v.ToString()); report.AppendLine(v.Warning);
                            foreach (Entry e in v.Entries.Values)
                                report.AppendLine(v.GetPath(e) + "\t" + e.Size + "\t" + (e.IsDirectory ? "dir" : e.IsLink ? "link" : "file"));
                        }
                        Report(args[2], report.ToString());
                    }
                }
                return 0;
            }
            Application.EnableVisualStyles(); Application.SetCompatibleTextRenderingDefault(false);
            if (args.Length == 3 && args[0] == "/smoke-devices") return SmokeDevices(args[1], args[2]);
            MainForm form = new MainForm();
            if (args.Length == 3 && args[0] == "/smoke-ui") {
                int ticks = 0; Timer timer = new Timer { Interval = 250 };
                form.Shown += delegate { form.OpenSource(args[1]); timer.Start(); };
                timer.Tick += delegate {
                    if (form.Ready) {
                        timer.Stop(); form.SelectLogForTest(); form.Refresh();
                        using (Bitmap screenshot = new Bitmap(form.Width, form.Height)) {
                            form.DrawToBitmap(screenshot, new Rectangle(0, 0, form.Width, form.Height));
                            screenshot.Save(args[2]);
                        }
                        form.Close();
                    } else if (++ticks > 120) { timer.Stop(); Environment.Exit(3); }
                };
            } else if (args.Length == 2 && args[0] == "/device") form.Shown += delegate { form.OpenSource(args[1]); };
            else if (args.Length == 1) form.Shown += delegate { form.OpenSource(args[0]); };
            Application.Run(form); return 0;
        } catch (Exception error) {
            if (!cli) MessageBox.Show(error.Message, "Lector BFS4", MessageBoxButtons.OK, MessageBoxIcon.Error);
            else {
                // GUI-subsystem exe: a sidecar preserves errors when no console is attached.
                try { Report(args[args.Length - 1] + ".error.txt", error.Message); } catch { }
            }
            return 1;
        }
    }
    static int SmokeDevices(string screenshotPath, string reportPath) {
        using (DevicePicker picker = new DevicePicker()) {
            Timer timer = new Timer { Interval = 200 };
            int ticks = 0, stage = 0; string selected = null;
            timer.Tick += delegate {
                if (++ticks > 150) Environment.Exit(3);
                if (picker.Loading) return;
                if (stage == 0) {
                    var catalog = DeviceCatalog.Scan(false);
                    if (catalog.Devices.Count == 0 || picker.DeviceCount == 0) Environment.Exit(4);
                    selected = catalog.Devices[0].Path;
                    if (!picker.SelectPath(selected)) Environment.Exit(5);
                    picker.RefreshDevices(); stage = 1;
                } else {
                    timer.Stop();
                    if (picker.SelectedPath != selected) Environment.Exit(6);
                    picker.Refresh();
                    using (Bitmap screenshot = new Bitmap(picker.Width, picker.Height)) {
                        picker.DrawToBitmap(screenshot, new Rectangle(0, 0, picker.Width, picker.Height));
                        screenshot.Save(screenshotPath);
                    }
                    picker.ConfirmSelection();
                }
            };
            picker.Shown += delegate { timer.Start(); };
            Application.Run(picker); timer.Dispose();
            if (picker.Selected == null || picker.Selected.Path != selected) return 7;
            Report(reportPath, "selected=" + picker.Selected.Path + "\r\nrefresh=ok\r\nsource_opened=false\r\n");
            return 0;
        }
    }
}
}

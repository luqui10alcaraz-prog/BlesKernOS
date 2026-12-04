using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.Management;
using System.Runtime.InteropServices;
using System.Security.Principal;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace BlesReader {
public sealed class DeviceInfo {
    public string Path, Model = "Modelo no disponible", Interface = "—";
    public ulong Size;
    public int Number;
    public string Capacity { get { return Size == 0 ? "No disponible" : (Size / (1024.0 * 1024 * 1024)).ToString("N1") + " GiB"; } }
}
public sealed class DeviceCatalog {
    public readonly List<DeviceInfo> Devices = new List<DeviceInfo>();
    public string Warning = "";
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern uint QueryDosDevice(string name, [Out] char[] buffer, int length);
    static DeviceInfo Get(Dictionary<string, DeviceInfo> found, string path) {
        Match match = Regex.Match(path ?? "", @"^\\\\\.\\PhysicalDrive([0-9]+)$", RegexOptions.IgnoreCase);
        int number;
        if (!match.Success || !Int32.TryParse(match.Groups[1].Value, out number)) return null;
        DeviceInfo device;
        if (!found.TryGetValue(path, out device)) {
            device = new DeviceInfo { Path = @"\\.\PhysicalDrive" + number, Number = number }; found.Add(path, device);
        }
        return device;
    }
    public static DeviceCatalog Scan(bool metadata) {
        DeviceCatalog result = new DeviceCatalog();
        Dictionary<string, DeviceInfo> found = new Dictionary<string, DeviceInfo>(StringComparer.OrdinalIgnoreCase);
        try {
            for (int length = 65536; ; length *= 2) {
                char[] names = new char[length]; uint count = QueryDosDevice(null, names, length);
                if (count != 0) {
                    foreach (string name in new string(names, 0, (int)count).Split('\0'))
                        Get(found, @"\\.\" + name);
                    break;
                }
                int error = Marshal.GetLastWin32Error();
                if (error != 122 || length >= 1048576) throw new Win32Exception(error);
            }
        } catch (Exception e) { result.Warning = "No se pudo consultar la lista nativa: " + e.Message; }
        if (metadata) {
            try {
                EnumerationOptions options = new EnumerationOptions { Timeout = TimeSpan.FromSeconds(8), ReturnImmediately = false };
                using (ManagementObjectSearcher search = new ManagementObjectSearcher(new ManagementScope(@"\\.\root\cimv2"),
                    new ObjectQuery("SELECT DeviceID, Model, Size, InterfaceType, PNPDeviceID FROM Win32_DiskDrive"), options))
                using (ManagementObjectCollection records = search.Get()) {
                    foreach (ManagementObject record in records) using (record) {
                        DeviceInfo device = Get(found, Convert.ToString(record["DeviceID"]));
                        if (device == null) continue;
                        string model = Convert.ToString(record["Model"]);
                        if (!String.IsNullOrWhiteSpace(model)) device.Model = model.Trim();
                        ulong size; if (UInt64.TryParse(Convert.ToString(record["Size"]), out size)) device.Size = size;
                        string connection = Convert.ToString(record["InterfaceType"]);
                        string pnp = Convert.ToString(record["PNPDeviceID"]);
                        device.Interface = pnp.StartsWith("USB", StringComparison.OrdinalIgnoreCase) ? "USB" :
                            String.IsNullOrWhiteSpace(connection) ? "—" : connection;
                    }
                }
            } catch (Exception e) {
                result.Warning += (result.Warning.Length > 0 ? " · " : "") +
                    "Modelo/capacidad no disponibles; podés elegir por número de disco. " + e.Message;
            }
        }
        result.Devices.AddRange(found.Values);
        result.Devices.Sort(delegate(DeviceInfo a, DeviceInfo b) { return a.Number.CompareTo(b.Number); });
        return result;
    }
}

public sealed class DevicePicker : Form {
    readonly ListView devices = new ListView { Dock = DockStyle.Fill, View = View.Details, FullRowSelect = true,
        HideSelection = false, MultiSelect = false };
    readonly Button refresh = new Button { Text = "Actualizar lista", AutoSize = true };
    readonly Button open = new Button { Text = "Abrir en solo lectura", AutoSize = true, Enabled = false };
    readonly Button cancel = new Button { Text = "Cancelar", AutoSize = true, DialogResult = DialogResult.Cancel };
    readonly Label info = new Label { Dock = DockStyle.Fill, AutoEllipsis = true, Padding = new Padding(8) };
    bool loading;
    public DeviceInfo Selected { get; private set; }
    public bool Loading { get { return loading; } }
    public int DeviceCount { get { return devices.Items.Count; } }
    public string SelectedPath { get { return devices.SelectedItems.Count == 1 ? ((DeviceInfo)devices.SelectedItems[0].Tag).Path : null; } }
    public bool SelectPath(string path) {
        foreach (ListViewItem row in devices.Items) {
            if (String.Equals(((DeviceInfo)row.Tag).Path, path, StringComparison.OrdinalIgnoreCase)) {
                row.Selected = true; row.Focused = true; row.EnsureVisible(); return true;
            }
        }
        return false;
    }
    public void ConfirmSelection() { if (open.Enabled) open.PerformClick(); }
    public DevicePicker() {
        Text = "Discos físicos y USB · BlesKernOS BFS4"; Width = 1000; Height = 470;
        MinimumSize = new Size(800, 380); StartPosition = FormStartPosition.CenterParent;
        AutoScaleMode = AutoScaleMode.Dpi;
        TableLayoutPanel layout = new TableLayoutPanel { Dock = DockStyle.Fill, RowCount = 4, ColumnCount = 1 };
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 64));
        layout.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 65));
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        layout.Controls.Add(new Label { Dock = DockStyle.Fill, Padding = new Padding(8),
            Text = "Seleccioná el disco o pendrive de BlesKernOS por número, modelo y capacidad.\r\nTambién aparecen dispositivos sin letra de unidad. Conectá el USB y pulsá «Actualizar lista»." }, 0, 0);
        devices.Columns.Add("Disco", 65); devices.Columns.Add("Modelo", 310); devices.Columns.Add("Interfaz", 85);
        devices.Columns.Add("Capacidad", 115); devices.Columns.Add("Dispositivo físico", 235);
        layout.Controls.Add(devices, 0, 1); layout.Controls.Add(info, 0, 2);
        FlowLayoutPanel buttons = new FlowLayoutPanel { Dock = DockStyle.Fill, AutoSize = true, Padding = new Padding(5) };
        buttons.Controls.AddRange(new Control[] { refresh, open, cancel }); layout.Controls.Add(buttons, 0, 3); Controls.Add(layout);
        CancelButton = cancel; AcceptButton = open;
        devices.SelectedIndexChanged += delegate { open.Enabled = !loading && devices.SelectedItems.Count == 1; };
        devices.DoubleClick += delegate { if (open.Enabled) open.PerformClick(); };
        open.Click += delegate {
            if (devices.SelectedItems.Count != 1 || loading) return;
            Selected = (DeviceInfo)devices.SelectedItems[0].Tag; DialogResult = DialogResult.OK; Close();
        };
        refresh.Click += delegate { RefreshDevices(); };
        Shown += delegate { RefreshDevices(); };
    }
    public void RefreshDevices() {
        if (loading) return;
        string selected = devices.SelectedItems.Count == 1 ? ((DeviceInfo)devices.SelectedItems[0].Tag).Path : null;
        loading = true; refresh.Enabled = open.Enabled = false; devices.Enabled = false; UseWaitCursor = true;
        info.Text = "Buscando discos y USB conectados…";
        TaskScheduler ui = TaskScheduler.FromCurrentSynchronizationContext();
        Task.Factory.StartNew(delegate { return DeviceCatalog.Scan(true); }).ContinueWith(delegate(Task<DeviceCatalog> task) {
            if (IsDisposed) return;
            loading = false; refresh.Enabled = devices.Enabled = true; UseWaitCursor = false;
            devices.Items.Clear();
            if (task.IsFaulted) { info.Text = task.Exception.GetBaseException().Message; return; }
            DeviceCatalog catalog = task.Result;
            foreach (DeviceInfo d in catalog.Devices) {
                ListViewItem row = new ListViewItem(d.Number.ToString()) { Tag = d };
                row.SubItems.Add(d.Model); row.SubItems.Add(d.Interface); row.SubItems.Add(d.Capacity); row.SubItems.Add(d.Path);
                devices.Items.Add(row);
                if (String.Equals(d.Path, selected, StringComparison.OrdinalIgnoreCase)) row.Selected = true;
            }
            info.Text = catalog.Warning.Length > 0 ? catalog.Warning : catalog.Devices.Count == 0 ?
                "No se encontraron discos. Conectá el dispositivo y actualizá la lista." :
                catalog.Devices.Count + " dispositivos · Solo lectura. Para abrirlos se necesitan permisos de administrador.";
            open.Enabled = devices.SelectedItems.Count == 1;
        }, ui);
    }
    public static bool IsAdministrator {
        get { using (WindowsIdentity identity = WindowsIdentity.GetCurrent())
            return new WindowsPrincipal(identity).IsInRole(WindowsBuiltInRole.Administrator); }
    }
    public static bool Relaunch(string path) {
        try {
            Process.Start(new ProcessStartInfo(Application.ExecutablePath, "/device \"" + path + "\"") {
                UseShellExecute = true, Verb = "runas", WindowStyle = ProcessWindowStyle.Normal });
            return true;
        } catch (Win32Exception e) {
            if (e.NativeErrorCode != 1223) MessageBox.Show(e.Message, "No se pudo abrir como administrador");
            return false;
        }
    }
}
}

using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Text;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace BlesReader {
public sealed class MainForm : Form {
    readonly Button openImage = new Button { Text = "Abrir imagen…", AutoSize = true };
    readonly Button openDevice = new Button { Text = "Discos físicos y USB…", AutoSize = true };
    readonly Button export = new Button { Text = "Extraer archivo…", AutoSize = true };
    readonly Button log = new Button { Text = "Extraer ATI_BOOT.TXT", AutoSize = true };
    readonly ComboBox volumes = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Width = 300 };
    readonly TreeView tree = new TreeView { Dock = DockStyle.Fill, HideSelection = false };
    readonly ListView files = new ListView { Dock = DockStyle.Fill, View = View.Details, FullRowSelect = true, MultiSelect = false, HideSelection = false };
    readonly TextBox preview = new TextBox { Dock = DockStyle.Fill, Multiline = true, ReadOnly = true,
        ScrollBars = ScrollBars.Both, WordWrap = false, Font = new Font("Consolas", 10) };
    readonly ToolStripStatusLabel status = new ToolStripStatusLabel { Spring = true, TextAlign = ContentAlignment.MiddleLeft };
    readonly Label sourceLabel = new Label { Dock = DockStyle.Fill, AutoEllipsis = true, Padding = new Padding(9, 6, 9, 3) };
    readonly FlowLayoutPanel bar = new FlowLayoutPanel { Dock = DockStyle.Fill, Padding = new Padding(5), WrapContents = true,
        AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink };
    Source source;
    Volume volume;
    bool busy;
    public MainForm() {
        Text = "BlesKernOS · Lector BFS4 1.1"; Width = 1120; Height = 750; MinimumSize = new Size(850, 580);
        StartPosition = FormStartPosition.CenterScreen; AutoScaleMode = AutoScaleMode.Dpi;
        bar.Controls.AddRange(new Control[] { openImage, openDevice, export, log, volumes });
        TableLayoutPanel layout = new TableLayoutPanel { Dock = DockStyle.Fill, RowCount = 4, ColumnCount = 1 };
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 30));
        layout.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        layout.RowStyles.Add(new RowStyle(SizeType.Absolute, 26));
        layout.Controls.Add(bar, 0, 0); layout.Controls.Add(sourceLabel, 0, 1);
        SplitContainer main = new SplitContainer { Dock = DockStyle.Fill, Width = 1000, FixedPanel = FixedPanel.Panel1,
            Panel1MinSize = 160, Panel2MinSize = 400, SplitterDistance = 250 };
        SplitContainer detail = new SplitContainer { Dock = DockStyle.Fill, Orientation = Orientation.Horizontal, Height = 550, SplitterDistance = 270 };
        main.Panel1.Controls.Add(tree); main.Panel2.Controls.Add(detail);
        detail.Panel1.Controls.Add(files); detail.Panel2.Controls.Add(preview);
        layout.Controls.Add(main, 0, 2);
        StatusStrip strip = new StatusStrip { Dock = DockStyle.Fill }; strip.Items.Add(status); layout.Controls.Add(strip, 0, 3);
        Controls.Add(layout);
        files.Columns.Add("Nombre", 310); files.Columns.Add("Tipo", 110); files.Columns.Add("Bytes", 130);
        openImage.Click += delegate { using (OpenFileDialog d = new OpenFileDialog { Filter = "Imágenes de disco|*.img;*.raw;*.bin|Todos los archivos|*.*", Title = "Abrir imagen BFS4" }) {
            if (d.ShowDialog(this) == DialogResult.OK) OpenSource(d.FileName);
        } };
        openDevice.Click += delegate { ChooseDevice(); };
        volumes.SelectedIndexChanged += delegate { if (!busy && volumes.SelectedItem != null) SelectVolume((Volume)volumes.SelectedItem); };
        tree.BeforeExpand += delegate(object sender, TreeViewCancelEventArgs e) { Populate(e.Node); };
        tree.AfterSelect += delegate(object sender, TreeViewEventArgs e) { if (e.Node.Tag is Entry) ShowDirectory((Entry)e.Node.Tag); };
        files.SelectedIndexChanged += delegate { PreviewSelection(); };
        files.DoubleClick += delegate {
            Entry e = Selected();
            if (e != null && e.IsDirectory && tree.SelectedNode != null) {
                Populate(tree.SelectedNode); tree.SelectedNode.Expand();
                foreach (TreeNode n in tree.SelectedNode.Nodes) if (n.Tag == e) { tree.SelectedNode = n; break; }
            }
        };
        export.Click += delegate { Entry e = Selected(); if (e != null && !e.IsDirectory) ExportEntry(e); };
        log.Click += delegate { try { ExportEntry(volume.Find("/ATI_BOOT.TXT")); } catch (Exception e) { Error(e); } };
        FormClosing += delegate(object sender, FormClosingEventArgs e) { if (busy) e.Cancel = true; };
        FormClosed += delegate { if (source != null) source.Dispose(); };
        status.Text = "Solo lectura · Abrí un dispositivo o una imagen de BlesKernOS.";
        sourceLabel.Text = "Los archivos se extraen a Windows; el dispositivo de origen se abre solo para lectura.";
        Buttons();
    }
    void Buttons() {
        openImage.Enabled = openDevice.Enabled = !busy;
        volumes.Enabled = !busy && source != null;
        tree.Enabled = files.Enabled = !busy;
        Entry e = Selected(); export.Enabled = !busy && e != null && !e.IsDirectory;
        log.Enabled = !busy && volume != null;
    }
    void Work(Action action, Action completed) {
        busy = true; UseWaitCursor = true; Buttons();
        TaskScheduler ui = TaskScheduler.FromCurrentSynchronizationContext();
        Task.Factory.StartNew(action).ContinueWith(delegate(Task t) {
            busy = false; UseWaitCursor = false;
            if (t.IsFaulted) Error(t.Exception.GetBaseException()); else completed();
            Buttons();
        }, ui);
    }
    void Error(Exception e) {
        status.Text = "No se completó la operación.";
        MessageBox.Show(this, e.Message, "Lector BFS4", MessageBoxButtons.OK, MessageBoxIcon.Information);
    }
    public void OpenSource(string path) {
        if (busy) return;
        Source opened = null; List<Volume> found = null;
        status.Text = "Leyendo y validando BFS4…";
        Work(delegate {
            try { opened = new Source(path); found = Volume.Discover(opened); }
            catch { if (opened != null) opened.Dispose(); throw; }
        }, delegate {
            if (source != null) source.Dispose();
            source = opened; volume = null; volumes.Items.Clear();
            foreach (Volume v in found) volumes.Items.Add(v);
            sourceLabel.Text = "Solo lectura · " + path;
            volumes.SelectedIndex = 0;
        });
    }
    TreeNode Node(Entry e) {
        TreeNode n = new TreeNode(e == volume.Root ? volume.Label + " /" : e.Name) { Tag = e };
        if (e.Children.Exists(delegate(Entry child) { return child.IsDirectory; })) n.Nodes.Add(new TreeNode());
        return n;
    }
    void Populate(TreeNode n) {
        if (n.Nodes.Count != 1 || n.Nodes[0].Tag != null) return;
        n.Nodes.Clear();
        foreach (Entry e in ((Entry)n.Tag).Children) if (e.IsDirectory) n.Nodes.Add(Node(e));
    }
    void SelectVolume(Volume selected) {
        volume = selected; tree.Nodes.Clear(); files.Items.Clear(); preview.Clear();
        TreeNode root = Node(volume.Root); tree.Nodes.Add(root); tree.SelectedNode = root; root.Expand();
        Buttons();
    }
    void ShowDirectory(Entry directory) {
        files.BeginUpdate(); files.Items.Clear(); preview.Clear();
        foreach (Entry e in directory.Children) {
            ListViewItem row = new ListViewItem(e.Name) { Tag = e };
            row.SubItems.Add(e.IsDirectory ? "Carpeta" : e.IsLink ? "Enlace (datos)" : "Archivo");
            row.SubItems.Add(e.IsDirectory ? "" : e.Size.ToString("N0")); files.Items.Add(row);
        }
        files.EndUpdate();
        status.Text = volume.GetPath(directory) + " · " + directory.Children.Count + " elementos · " +
            (volume.Warning.Length == 0 ? "Solo lectura" : volume.Warning);
        Buttons();
    }
    Entry Selected() { return files.SelectedItems.Count == 1 ? files.SelectedItems[0].Tag as Entry : null; }
    void PreviewSelection() {
        Buttons(); preview.Clear(); Entry e = Selected();
        if (busy || e == null || e.IsDirectory) return;
        try {
            byte[] bytes = volume.Preview(e, 65536);
            if (Array.IndexOf(bytes, (byte)0) >= 0) { preview.Text = "Archivo binario. Usá «Extraer archivo…» para guardarlo en Windows."; return; }
            preview.Text = Encoding.UTF8.GetString(bytes).Replace("\0", "");
            if (e.Size > 65536) preview.AppendText("\r\n\r\n[Vista previa limitada a 64 KiB. La extracción guarda el archivo completo.]");
        } catch (Exception error) { Error(error); }
    }
    void ExportEntry(Entry e) {
        if (busy || e.IsDirectory) return;
        string name = e.Name;
        foreach (char bad in Path.GetInvalidFileNameChars()) name = name.Replace(bad, '_');
        using (SaveFileDialog d = new SaveFileDialog { FileName = name, Filter = "Todos los archivos|*.*", Title = "Extraer a Windows", OverwritePrompt = true }) {
            if (d.ShowDialog(this) != DialogResult.OK) return;
            string destination = d.FileName;
            status.Text = "Extrayendo " + e.Name + "…";
            Work(delegate { volume.Export(e, destination); }, delegate {
                status.Text = "Guardado en " + destination;
                MessageBox.Show(this, "Archivo extraído:\r\n" + destination, "Lector BFS4", MessageBoxButtons.OK, MessageBoxIcon.Information);
            });
        }
    }
    void ChooseDevice() {
        using (DevicePicker picker = new DevicePicker()) {
            if (picker.ShowDialog(this) != DialogResult.OK) return;
            string path = picker.Selected.Path;
            if (!DevicePicker.IsAdministrator) {
                if (DevicePicker.Relaunch(path)) Close();
            } else OpenSource(path);
        }
    }
    // Deterministic visual smoke test, used by the repository test harness.
    public bool Ready { get { return !busy && volume != null; } }
    public void SelectLogForTest() {
        foreach (ListViewItem item in files.Items) if (((Entry)item.Tag).Name == "ATI_BOOT.TXT") {
            item.Selected = true; item.Focused = true; item.EnsureVisible(); break;
        }
    }
}
}

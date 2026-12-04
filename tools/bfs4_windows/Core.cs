// Offline BFS4 reader. Source handles never request write access.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using Microsoft.Win32.SafeHandles;

namespace BlesReader {
public sealed class Source : IDisposable {
    FileStream file;
    SafeFileHandle disk;
    IntPtr buffer;
    int sector;
    const int BufferSize = 1024 * 1024;
    public readonly string PathName;
    public long Length { get; private set; }
    public bool IsDevice { get { return disk != null; } }
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern SafeFileHandle CreateFile(string name, uint access, uint share,
        IntPtr security, uint creation, uint flags, IntPtr template);
    [DllImport("kernel32.dll", SetLastError=true)]
    static extern bool DeviceIoControl(SafeFileHandle h, uint code, IntPtr input,
        int inputSize, byte[] output, int size, out int returned, IntPtr overlapped);
    [DllImport("kernel32.dll", SetLastError=true)]
    static extern bool SetFilePointerEx(SafeFileHandle h, long offset, out long position, uint origin);
    [DllImport("kernel32.dll", SetLastError=true)]
    static extern bool ReadFile(SafeFileHandle h, IntPtr data, int size, out int read, IntPtr overlapped);
    [DllImport("kernel32.dll", SetLastError=true)]
    static extern IntPtr VirtualAlloc(IntPtr address, UIntPtr size, uint allocation, uint protection);
    [DllImport("kernel32.dll")]
    static extern bool VirtualFree(IntPtr address, UIntPtr size, uint freeType);

    public Source(string path) {
        PathName = path;
        try {
            if (Regex.IsMatch(path, @"^\\\\\.\\PhysicalDrive[0-9]+$", RegexOptions.IgnoreCase)) {
                // GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, OPEN_EXISTING.
                disk = CreateFile(path, 0x80000000, 3, IntPtr.Zero, 3, 0, IntPtr.Zero);
                if (disk.IsInvalid) throw new Win32Exception(Marshal.GetLastWin32Error(),
                    "No se pudo abrir el disco. Para dispositivos, ejecutá como administrador.");
                byte[] geometry = new byte[32]; int returned;
                if (!DeviceIoControl(disk, 0x70000, IntPtr.Zero, 0, geometry,
                    geometry.Length, out returned, IntPtr.Zero) || returned < 24)
                    throw new Win32Exception(Marshal.GetLastWin32Error(), "No se pudo leer la geometría del dispositivo.");
                sector = checked((int)Bits.U32(geometry, 20));
                if (sector < 512 || sector > 65536 || (sector & (sector - 1)) != 0)
                    throw new InvalidDataException("Tamaño de sector no compatible.");
                byte[] size = new byte[8];
                if (!DeviceIoControl(disk, 0x7405c, IntPtr.Zero, 0, size, 8, out returned, IntPtr.Zero) || returned != 8)
                    throw new Win32Exception(Marshal.GetLastWin32Error(), "No se pudo leer el tamaño del disco.");
                Length = checked((long)Bits.U64(size, 0));
                buffer = VirtualAlloc(IntPtr.Zero, (UIntPtr)BufferSize, 0x3000, 4);
                if (buffer == IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error());
            } else {
                if (path.StartsWith(@"\\.\") || path.StartsWith(@"\\?\"))
                    throw new IOException("Elegí una imagen normal o un PhysicalDrive de la lista de dispositivos.");
                file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read);
                Length = file.Length;
            }
        } catch { Dispose(); throw; }
    }
    public byte[] Read(long offset, int count) {
        if (offset < 0 || count < 0 || offset > Length || count > Length - offset)
            throw new InvalidDataException("Lectura fuera de los límites de la fuente.");
        byte[] result = new byte[count];
        if (file != null) {
            file.Position = offset;
            for (int done = 0; done < count;) {
                int n = file.Read(result, done, count - done);
                if (n == 0) throw new EndOfStreamException();
                done += n;
            }
        } else {
            for (int done = 0; done < count;) {
                long position = offset + done;
                long aligned = position - position % sector;
                int skip = (int)(position - aligned);
                int wanted = Math.Min(count - done, BufferSize - skip);
                int size = ((wanted + skip + sector - 1) / sector) * sector;
                long actual; int n;
                if (!SetFilePointerEx(disk, aligned, out actual, 0) ||
                    !ReadFile(disk, buffer, size, out n, IntPtr.Zero))
                    throw new Win32Exception(Marshal.GetLastWin32Error(), "Error al leer el dispositivo.");
                if (n < wanted + skip) throw new EndOfStreamException();
                Marshal.Copy(IntPtr.Add(buffer, skip), result, done, wanted);
                done += wanted;
            }
        }
        return result;
    }
    public void Dispose() {
        if (file != null) { file.Dispose(); file = null; }
        if (disk != null) { disk.Dispose(); disk = null; }
        if (buffer != IntPtr.Zero) { VirtualFree(buffer, UIntPtr.Zero, 0x8000); buffer = IntPtr.Zero; }
    }
}

public static class Bits {
    public static uint U32(byte[] b, int p) { return BitConverter.ToUInt32(b, p); }
    public static ulong U64(byte[] b, int p) { return BitConverter.ToUInt64(b, p); }
    static readonly uint[] Table = MakeTable();
    static uint[] MakeTable() {
        uint[] t = new uint[256];
        for (uint i = 0; i < 256; i++) {
            uint c = i;
            for (int k = 0; k < 8; k++) c = (c >> 1) ^ ((c & 1) != 0 ? 0xedb88320U : 0);
            t[i] = c;
        }
        return t;
    }
    public static uint Crc(byte[] b, int length, int zeroOffset, int zeroLength) {
        uint c = 0xffffffff;
        for (int i = 0; i < length; i++) {
            byte v = i >= zeroOffset && i < zeroOffset + zeroLength ? (byte)0 : b[i];
            c = Table[(c ^ v) & 255] ^ (c >> 8);
        }
        return ~c;
    }
    public static string Text(byte[] b, int p, int length) {
        int end = p;
        while (end < p + length && b[end] != 0) end++;
        return new UTF8Encoding(false, true).GetString(b, p, end - p);
    }
    public static string Fold(string name) {
        char[] chars = name.ToCharArray();
        for (int i = 0; i < chars.Length; i++)
            if (chars[i] >= 'A' && chars[i] <= 'Z') chars[i] = (char)(chars[i] + 32);
        return new string(chars);
    }
    public static void Need(bool ok, string reason) {
        if (!ok) throw new InvalidDataException(reason);
    }
}
public sealed class Entry {
    public uint Id, Parent;
    public ulong Size, Modified;
    public ushort Mode;
    public string Name;
    public readonly List<Extent> Extents = new List<Extent>();
    public readonly List<Entry> Children = new List<Entry>();
    public bool IsDirectory { get { return (Mode & 0xf000) == 0x4000; } }
    public bool IsLink { get { return (Mode & 0xf000) == 0xa000; } }
}
public sealed class Extent { public uint Start, Count; }
sealed class Candidate { public long Start, End, Partition; }

public sealed class Volume {
    public readonly Source Source;
    public readonly long Start, End, Partition;
    public string Label { get; private set; }
    public string Warning { get; private set; }
    public Entry Root { get; private set; }
    public readonly Dictionary<uint, Entry> Entries = new Dictionary<uint, Entry>();
    uint total, dataStart;
    byte[] allocation;
    static bool Used(byte[] map, uint n) { return (map[n / 8] & (1 << (int)(n % 8))) != 0; }
    static bool Fits(uint start, uint count, uint limit) { return count != 0 && start < limit && count <= limit - start; }
    public override string ToString() { return Label + " · BFS4 · offset " + Start; }
    Volume(Source source, Candidate c) { Source = source; Start = c.Start; End = c.End; Partition = c.Partition; }

    public static List<Volume> Discover(Source source) {
        List<Candidate> candidates = new List<Candidate>();
        AddCandidates(candidates, 0, source.Length);
        if (source.Length >= 512) {
            byte[] mbr = source.Read(0, 512);
            if (mbr[510] == 0x55 && mbr[511] == 0xaa) {
                for (int i = 0; i < 4; i++) {
                    int p = 446 + i * 16;
                    if (mbr[p + 4] == 0xee)
                        throw new InvalidDataException("Esta versión admite BFS4 directo o particiones MBR primarias; GPT todavía no.");
                    long start = (long)Bits.U32(mbr, p + 8) * 512;
                    long size = (long)Bits.U32(mbr, p + 12) * 512;
                    if ((mbr[p] == 0 || mbr[p] == 0x80) && mbr[p + 4] != 0 &&
                        start >= 512 && size > 0 && start < source.Length && size <= source.Length - start)
                        AddCandidates(candidates, start, start + size);
                }
            }
        }
        List<Volume> volumes = new List<Volume>();
        HashSet<long> seen = new HashSet<long>();
        List<string> errors = new List<string>();
        foreach (Candidate c in candidates) {
            if (c.Start > c.End - 4096 || !seen.Add(c.Start)) continue;
            byte[] magic = source.Read(c.Start, 4);
            if (Bits.U32(magic, 0) != 0x34534642) continue;
            try {
                Volume volume = new Volume(source, c);
                volume.Load(); volumes.Add(volume);
            } catch (InvalidDataException e) { errors.Add("Offset " + c.Start + ": " + e.Message); }
        }
        if (volumes.Count == 0) throw new InvalidDataException(errors.Count != 0 ?
            String.Join(Environment.NewLine, errors.ToArray()) :
            "No se encontró BFS4. Se admiten imágenes ATA/USB y particiones MBR primarias de BlesKernOS 0.10; FAT y BFS32 no están incluidos.");
        return volumes;
    }
    static void AddCandidates(List<Candidate> list, long partition, long end) {
        list.Add(new Candidate { Start = partition + 4096L * 512, End = end, Partition = partition });
        list.Add(new Candidate { Start = partition, End = end, Partition = partition });
    }
    byte[] Block(uint block, int size) {
        Bits.Need(block < total && size >= 0 && size <= (long)(total - block) * 4096,
            "Lectura fuera del volumen BFS4.");
        return Source.Read(Start + (long)block * 4096, size);
    }
    void Journal() {
        if (Start != Partition + 4096L * 512) return;
        byte[][] banks = { Source.Read(Partition + 3840L * 512, 512),
                           Source.Read(Partition + 3841L * 512, 512) };
        byte[] chosen = null;
        foreach (byte[] b in banks) {
            uint active = Bits.U32(b, 12), count = Bits.U32(b, 16);
            if (Bits.U32(b, 0) != 0x314a3442 || active > 1 || count > 120 ||
                (active == 0 && count != 0) || Bits.U32(b, 20) != Start / 512 ||
                Bits.U32(b, 24) <= Start / 512 || Bits.U32(b, 24) > Source.Length / 512 ||
                Bits.Crc(b, 508, -1, 0) != Bits.U32(b, 508)) continue;
            uint delta = chosen == null ? 0 : unchecked(Bits.U32(b, 4) - Bits.U32(chosen, 4));
            if (chosen == null || (delta != 0 && delta < 0x80000000)) chosen = b;
        }
        if (chosen != null) {
            Bits.Need(Bits.U32(chosen, 12) == 0,
                "Hay una transacción BFS4 pendiente. Este lector no modifica ni recupera el disco. Conservá una imagen para analizarla.");
        } else {
            byte[] region = Source.Read(Partition + 3840L * 512, 242 * 512);
            foreach (byte b in region) Bits.Need(b == 0,
                "Journal BFS4 desconocido o dañado. Se rechazó la lectura de archivos.");
        }
    }
    void Load() {
        byte[] s = Source.Read(Start, 4096);
        Bits.Need(Bits.U32(s, 4) == 0x20000 && Bits.U32(s, 8) == 4096,
            "Versión o tamaño de bloque BFS4 no compatible.");
        Bits.Need(Bits.Crc(s, 108, 104, 4) == Bits.U32(s, 104), "CRC de supermanzana incorrecto.");
        total = Bits.U32(s, 12); dataStart = Bits.U32(s, 52);
        uint free = Bits.U32(s, 16), bm = Bits.U32(s, 20), bmc = Bits.U32(s, 24);
        uint im = Bits.U32(s, 28), imc = Bits.U32(s, 32), table = Bits.U32(s, 36);
        uint tableBlocks = Bits.U32(s, 40), count = Bits.U32(s, 44), root = Bits.U32(s, 48);
        uint state = Bits.U32(s, 56);
        Bits.Need(total != 0 && total <= (End - Start) / 4096 && free <= total &&
            dataStart > 0 && dataStart < total && count >= 2 && count <= 262144 &&
            root > 0 && root < count &&
            Fits(bm, bmc, dataStart) && Fits(im, imc, dataStart) && Fits(table, tableBlocks, dataStart) &&
            bm > 0 && im >= (ulong)bm + bmc && table >= (ulong)im + imc &&
            (ulong)bmc * 4096 >= ((ulong)total + 7) / 8 && bmc <= 16384 &&
            (ulong)imc * 4096 >= ((ulong)count + 7) / 8 && imc <= 8 &&
            (ulong)tableBlocks * 4096 >= (ulong)count * 256 && tableBlocks <= 16384,
            "Geometría BFS4 inválida o superior a los límites de este lector (64 MiB por tabla).");
        Bits.Need(state == 0x434c454e || state == 0x44495254, "Estado BFS4 inválido.");
        Journal();
        Warning = state == 0x44495254 ? "Volumen DIRTY: se validaron los metadatos; los datos de archivos no tienen checksum." : "";
        Label = Bits.Text(s, 72, 32);
        if (Label.Length == 0) Label = "BlesKernOS";
        allocation = Block(bm, checked((int)bmc * 4096));
        byte[] inodeMap = Block(im, checked((int)imc * 4096));
        byte[] inodes = Block(table, checked((int)count * 256));
        for (uint n = 0; n < dataStart; n++) Bits.Need(Used(allocation, n), "Metadatos sin reservar en bitmap.");
        Bits.Need(Used(inodeMap, 0) && Used(inodeMap, root), "Falta el inodo raíz o reservado.");
        List<Extent> owned = new List<Extent>();
        HashSet<string> names = new HashSet<string>(StringComparer.Ordinal);
        for (uint id = 1; id < count; id++) {
            if (!Used(inodeMap, id)) continue;
            byte[] raw = new byte[256]; Array.Copy(inodes, (long)id * 256, raw, 0, 256);
            Bits.Need(Bits.U32(raw, 0) == id && Bits.Crc(raw, 256, 248, 4) == Bits.U32(raw, 248),
                "Inodo " + id + ": ID o CRC inválido.");
            Entry e = new Entry { Id = id, Parent = Bits.U32(raw, 4), Size = Bits.U64(raw, 8),
                Mode = BitConverter.ToUInt16(raw, 16), Modified = Bits.U64(raw, 28), Name = Bits.Text(raw, 120, 128) };
            Bits.Need(e.IsDirectory || e.IsLink || (e.Mode & 0xf000) == 0x8000, "Tipo de inodo no compatible.");
            Bits.Need(e.Name.Length > 0 && (id == root ? e.Name == "/" :
                e.Name != "." && e.Name != ".." && e.Name.IndexOf('/') < 0 && e.Name.IndexOf('\\') < 0), "Nombre inválido en inodo " + id);
            Bits.Need(names.Add(e.Parent + ":" + Bits.Fold(e.Name)), "Nombre duplicado en un directorio.");
            uint extents = Bits.U32(raw, 48), indirect = Bits.U32(raw, 116);
            Bits.Need(extents <= 520, "Demasiados extents en inodo " + id);
            byte[] more = null;
            if (indirect != 0) { Own(owned, indirect, 1); more = Block(indirect, 4096); }
            Bits.Need(extents <= 8 || more != null, "Falta la tabla indirecta.");
            ulong blocks = 0;
            for (uint k = 0; k < extents; k++) {
                byte[] bytes = k < 8 ? raw : more;
                int p = k < 8 ? 52 + (int)k * 8 : (int)(k - 8) * 8;
                uint begin = Bits.U32(bytes, p), length = Bits.U32(bytes, p + 4);
                Own(owned, begin, length);
                e.Extents.Add(new Extent { Start = begin, Count = length }); blocks += length;
            }
            Bits.Need(e.Size <= (ulong)total * 4096 && blocks == (e.Size + 4095) / 4096,
                "Tamaño y extents no coinciden en inodo " + id);
            Entries.Add(id, e);
        }
        owned.Sort(delegate(Extent a, Extent b) { return a.Start.CompareTo(b.Start); });
        for (int i = 1; i < owned.Count; i++)
            Bits.Need((ulong)owned[i - 1].Start + owned[i - 1].Count <= owned[i].Start, "Extents superpuestos.");
        Bits.Need(Entries.ContainsKey(root) && Entries[root].IsDirectory && Entries[root].Parent == root, "Raíz inválida.");
        Root = Entries[root];
        foreach (Entry e in Entries.Values) {
            if (e == Root) continue;
            Bits.Need(Entries.ContainsKey(e.Parent) && Entries[e.Parent].IsDirectory, "Padre inexistente o no es carpeta.");
            Entries[e.Parent].Children.Add(e);
        }
        HashSet<uint> reached = new HashSet<uint>(); Queue<Entry> pending = new Queue<Entry>();
        pending.Enqueue(Root);
        while (pending.Count != 0) {
            Entry e = pending.Dequeue();
            Bits.Need(reached.Add(e.Id), "Ciclo en directorios.");
            foreach (Entry child in e.Children) pending.Enqueue(child);
            e.Children.Sort(delegate(Entry a, Entry b) {
                int d = b.IsDirectory.CompareTo(a.IsDirectory);
                return d != 0 ? d : StringComparer.OrdinalIgnoreCase.Compare(a.Name, b.Name);
            });
        }
        Bits.Need(reached.Count == Entries.Count, "Hay inodos desconectados o ciclos de directorio.");
    }
    void Own(List<Extent> ranges, uint begin, uint count) {
        Bits.Need(begin >= dataStart && Fits(begin, count, total), "Extent fuera del área de datos.");
        Bits.Need(ranges.Count < 1000000, "Demasiados extents para este lector.");
        for (uint b = begin; b < (ulong)begin + count; b++)
            Bits.Need(Used(allocation, b), "Extent no asignado en bitmap.");
        ranges.Add(new Extent { Start = begin, Count = count });
    }
    public Entry Find(string path) {
        Entry current = Root;
        foreach (string part in path.Split(new char[] { '/' }, StringSplitOptions.RemoveEmptyEntries)) {
            Entry next = current.Children.Find(delegate(Entry e) { return Bits.Fold(e.Name) == Bits.Fold(part); });
            if (next == null) throw new FileNotFoundException("No existe en BFS4: " + path);
            current = next;
        }
        return current;
    }
    public string GetPath(Entry e) {
        List<string> parts = new List<string>();
        while (e != Root) { parts.Add(e.Name); e = Entries[e.Parent]; }
        parts.Reverse(); return "/" + String.Join("/", parts.ToArray());
    }
    public byte[] Preview(Entry e, int limit) {
        using (MemoryStream output = new MemoryStream()) { Copy(e, output, Math.Min(e.Size, (ulong)limit)); return output.ToArray(); }
    }
    void Copy(Entry e, Stream output, ulong remaining) {
        Bits.Need(!e.IsDirectory, "Elegí un archivo.");
        foreach (Extent x in e.Extents) {
            long at = Start + (long)x.Start * 4096;
            ulong bytes = Math.Min(remaining, (ulong)x.Count * 4096);
            while (bytes > 0) {
                int size = (int)Math.Min(bytes, 1024UL * 1024);
                byte[] data = Source.Read(at, size); output.Write(data, 0, size);
                at += size; remaining -= (ulong)size; bytes -= (ulong)size;
            }
            if (remaining == 0) return;
        }
        Bits.Need(remaining == 0, "Archivo truncado.");
    }
    public void Export(Entry e, string destination) {
        if (destination.StartsWith(@"\\.\") || destination.StartsWith(@"\\?\"))
            throw new IOException("El destino debe ser un archivo normal de Windows.");
        string full = Path.GetFullPath(destination);
        if (!Source.IsDevice && String.Equals(full, Path.GetFullPath(Source.PathName), StringComparison.OrdinalIgnoreCase))
            throw new IOException("El destino no puede ser la imagen de origen.");
        if (File.Exists(full)) throw new IOException("El archivo de destino ya existe. Elegí otro nombre.");
        string temp = Path.Combine(Path.GetDirectoryName(full), ".bfs4-" + Guid.NewGuid().ToString("N") + ".part");
        try {
            using (FileStream output = new FileStream(temp, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                Copy(e, output, e.Size);
            File.Move(temp, full);
        } finally { if (File.Exists(temp)) File.Delete(temp); }
    }
}
}

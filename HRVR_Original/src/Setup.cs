using System;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Net;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Windows.Forms;
using Microsoft.Win32.SafeHandles;

internal static partial class Setup
{
#if MOD_LOADER
    const string Title = "Dimobox • Hard Reset Redux Mods";
    const string Folder = "ModsGame";
#else
    const string Title = "Dimobox • Hard Reset Redux VR";
    const string Folder = "Game";
#endif
    const string Package = "ReShade_Setup_6.8.0_Addon.exe";
    const string PackageHash = "AFE4C8F13048306307983B8B3D41D5BF00A86820440B0E57DEA10950E1176445";
    const string DllHash = "0CEE63F9C9F13F3AC909C5B4903F4DBB4B719A7AB3B4F13B0DEAF83C814B94F7";
    static readonly string[] GameFiles = {
        "hr.x64.exe", "atiags.dll", "fmodex64.dll", "fmod_event64.dll",
        "fmod_event_net64.dll", "steam_api64.dll"
    };
    static readonly string[] Maps = {
#if MOD_LOADER
        "hl2view",
#endif
        "level11", "level2", "low3", "low3b", "low4", "mid1", "mid3", "scripts",
        "dlc0_hall_surv", "dlc0_pad_surv", "dlc1_boss_arena", "dlc1_boss_arena_surv",
        "dlc1_crusher", "dlc1_factory", "dlc1_factory_inside", "dlc1_factory_inside_surv", "dlc1_junkyard"
    };
    static readonly Assembly Self = Assembly.GetExecutingAssembly();
    static readonly string Root = Path.GetDirectoryName(Self.Location);
    static readonly string Profile = Path.Combine(Root, "HRVR_Original");
    static readonly string Game = Path.Combine(Profile, Folder);

    [StructLayout(LayoutKind.Sequential)]
    struct FileId
    {
        public uint attributes;
        public System.Runtime.InteropServices.ComTypes.FILETIME created, accessed, written;
        public uint volume, sizeHi, sizeLo, links, indexHi, indexLo;
    }

    [DllImport("kernel32.dll", SetLastError=true)]
    static extern bool GetFileInformationByHandle(SafeFileHandle file, out FileId info);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern bool CreateHardLink(string link, string target, IntPtr reserved);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern bool MoveFileEx(string from, string to, uint flags);

    static FileId Identify(string path)
    {
        FileId id;
        using (var file = File.Open(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
            if (!GetFileInformationByHandle(file.SafeFileHandle, out id))
                throw new Win32Exception(Marshal.GetLastWin32Error());
        return id;
    }

    static bool Exists(string path, bool directory)
    {
        FileAttributes a;
        try { a = File.GetAttributes(path); }
        catch (FileNotFoundException) { return false; }
        catch (DirectoryNotFoundException) { return false; }
        if ((a & FileAttributes.ReparsePoint) != 0 || ((a & FileAttributes.Directory) != 0) != directory)
            throw new IOException("Недопустимый тип файла или ссылка в пути " + path);
        return true;
    }

    static void CheckFolders(string folder)
    {
        for (var dir = new DirectoryInfo(folder); dir != null; dir = dir.Parent)
            if (!Exists(dir.FullName, true)) throw new DirectoryNotFoundException(dir.FullName);
    }

    static void EnsureFolder(string path)
    {
        if (Exists(path, true)) return;
        EnsureFolder(Path.GetDirectoryName(path));
        Directory.CreateDirectory(path);
        CheckFolders(path);
    }

    static bool WritableTarget(string path)
    {
        if (!Exists(path, false)) return false;
        if (Identify(path).links != 1)
            throw new IOException("Файл VR связан с другой папкой. Запись отменена.\n" + path);
        return true;
    }

    // Include files the internal launcher and the game can write, such as logs.
    // The only permitted shared files are the original read-only archive inputs.
    static void CheckTree(string folder)
    {
        foreach (string dir in Directory.GetDirectories(folder))
        {
            Exists(dir, true);
            CheckTree(dir);
        }
        foreach (string file in Directory.GetFiles(folder))
        {
            bool archive = false;
            if (folder == Game)
                foreach (string map in Maps)
                    if (String.Equals(Path.GetFileName(file), "pc_arch_" + map + ".bin",
                                      StringComparison.OrdinalIgnoreCase)) { archive = true; break; }
            if (archive) Exists(file, false);
            else WritableTarget(file);
        }
    }

    static string Hash(Stream stream)
    {
        using (var sha = SHA256.Create())
            return BitConverter.ToString(sha.ComputeHash(stream)).Replace("-", "");
    }

    static string HashFile(string path)
    {
        using (var stream = File.OpenRead(path)) return Hash(stream);
    }

    // Create a private sibling, then rename it. Never open an existing target for writing.
    static void Install(string relative, byte[] bytes, bool keep = false)
    {
        string dest = Path.Combine(Game, relative);
        string parent = Path.GetDirectoryName(dest);
        EnsureFolder(parent);
        CheckFolders(parent);
        bool exists = WritableTarget(dest);
        if (exists && (keep || HashFile(dest) == Hash(new MemoryStream(bytes, false)))) return;
        string temp = Path.Combine(parent, Guid.NewGuid().ToString("N") + ".tmp");
        bool created = false;
        try
        {
            using (var file = new FileStream(temp, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                created = true;
                file.Write(bytes, 0, bytes.Length);
                file.Flush(true);
            }
            // MOVEFILE_WRITE_THROUGH, plus REPLACE_EXISTING only for managed updates.
            if (!MoveFileEx(temp, dest, exists && !keep ? 9u : 8u))
                throw new IOException("Не удалось обновить " + dest + ". Закройте игру и повторите запуск.",
                                      new Win32Exception(Marshal.GetLastWin32Error()));
            created = false;
        }
        finally { if (created) File.Delete(temp); }
    }

    static byte[] Read(Stream input)
    {
        using (var output = new MemoryStream()) { input.CopyTo(output); return output.ToArray(); }
    }

    static void Embed(string name, string folder = "", bool keep = false)
    {
        using (Stream input = Self.GetManifestResourceStream(name))
        {
            if (input == null) throw new InvalidDataException("В сборке отсутствует " + name);
            Install(Path.Combine(folder, name), Read(input), keep);
        }
    }

    static void ReShade()
    {
        string dll = Path.Combine(Game, "dxgi.dll");
        if (WritableTarget(dll) && HashFile(dll) == DllHash) return;
        using (var bundled = Self.GetManifestResourceStream("dxgi.dll")) {
            if (bundled != null) {
                byte[] runtime = Read(bundled);
                if (Hash(new MemoryStream(runtime, false)) != DllHash)
                    throw new InvalidDataException("Проверка встроенного ReShade не пройдена.");
                Install("dxgi.dll",runtime);
                return;
            }
        }
        // The official setup is only a byte source. It is never executed.
        string cache = Path.Combine(Profile, "build");
        string setup = Path.Combine(cache, Package);
        byte[] bytes;
        if (Exists(cache, true) && Exists(setup, false)) bytes = File.ReadAllBytes(setup);
        else
        {
            ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12;
            using (var client = new WebClient())
                bytes = client.DownloadData("https://reshade.me/downloads/" + Package);
        }
        if (Hash(new MemoryStream(bytes, false)) != PackageHash)
            throw new InvalidDataException("Не совпала контрольная сумма пакета ReShade 6.8.0. Установка отменена.");
        byte[] component;
        using (var data = new MemoryStream(bytes, 153088, 4310459 - 153088, false))
        using (var zip = new ZipArchive(data, ZipArchiveMode.Read))
        using (var input = zip.GetEntry("ReShade64.dll").Open())
            component = Read(input);
        if (Hash(new MemoryStream(component, false)) != DllHash)
            throw new InvalidDataException("Не совпала контрольная сумма ReShade64.dll. Установка отменена.");
        Install("dxgi.dll", component);
    }

    static void Archive(string name)
    {
        string source = Path.Combine(Root, name);
        string target = Path.Combine(Game, name);
        if (!Exists(target, false))
        {
            CheckFolders(Game);
            if (!CreateHardLink(target, source, IntPtr.Zero))
                throw new IOException("Нельзя подключить " + name + ". Нужен диск с поддержкой жёстких ссылок, например NTFS.",
                                      new Win32Exception(Marshal.GetLastWin32Error()));
        }
        FileId a = Identify(source), b = Identify(target);
        if (a.volume != b.volume || a.indexHi != b.indexHi || a.indexLo != b.indexLo)
            throw new IOException("Архив в профиле VR отличается от оригинала. Переместите старый файл из профиля и повторите запуск.\n" + target);
    }

    static void CopyData(string relative)
    {
        string dir = Path.Combine(Root, relative);
        if (!Exists(dir, true)) return;
        foreach (string file in Directory.GetFiles(dir))
        {
            Exists(file, false);
            Install(Path.Combine(relative, Path.GetFileName(file)), File.ReadAllBytes(file),
                    String.Equals(Path.GetExtension(file), ".ini", StringComparison.OrdinalIgnoreCase));
        }
        foreach (string child in Directory.GetDirectories(dir))
            CopyData(Path.Combine(relative, Path.GetFileName(child)));
    }

#if MOD_LOADER
    static void Mods()
    {
        Embed("Dimobox-Sandbox.exe", "Sandbox");
        Embed("openxr_loader.dll", "Sandbox");
        foreach (string font in new[] {"hr_menu.fnt", "hr_menu_0.a8", "hr_menu_LICENSE.txt"})
            Embed(font, @"Sandbox\assets\fonts");
        Embed("Mods.ini", "", true);
        string folder = Path.Combine(Root, "DimoboxMods");
        var list = new StringBuilder();
        if (Exists(folder, true))
        {
            string[] files = Directory.GetFiles(folder, "*.nut");
            Array.Sort(files, StringComparer.OrdinalIgnoreCase);
            foreach (string path in files)
            {
                string name = Path.GetFileNameWithoutExtension(path);
                if (!Exists(path, false) || !System.Text.RegularExpressions.Regex.IsMatch(name, @"^[A-Za-z0-9_-]{1,48}$") ||
                    !String.Equals(Path.GetExtension(path), ".nut", StringComparison.OrdinalIgnoreCase) ||
                    new FileInfo(path).Length > 4 * 1024 * 1024) continue;
                Install(@"data\scriptsbin64\gameplay\debug\dbmod_" + name + ".nut", File.ReadAllBytes(path));
                list.AppendLine(name);
            }
        }
        Install("mods.list", Encoding.ASCII.GetBytes(list.ToString()));
    }
#endif
    static void Prepare(bool interactive)
    {
        CheckFolders(Root);
        foreach (string file in GameFiles)
            if (!Exists(Path.Combine(Root, file), false))
                throw new FileNotFoundException("Поместите оба файла запуска в папку установленной игры рядом с hr.x64.exe. Не найден " + file);
        foreach (string map in Maps)
            if (!Exists(Path.Combine(Root, "pc_arch_" + map + ".bin"), false) && !map.StartsWith("dlc") && map != "hl2view")
                throw new FileNotFoundException("Проверьте целостность игры в Steam. Отсутствует pc_arch_" + map + ".bin");

        EnsureFolder(Profile);
        EnsureFolder(Game);
        CheckTree(Game);
        ReShade();
#if MOD_LOADER
        ImportLocalGames(interactive);
#endif
        foreach (string file in GameFiles) Install(file, File.ReadAllBytes(Path.Combine(Root, file)));
        foreach (string map in Maps)
        {
            string name = "pc_arch_" + map + ".bin";
            if (Exists(Path.Combine(Root, name), false)) Archive(name);
        }
        if (Exists(Path.Combine(Root, "data"), true))
            foreach (string dir in new[] {"fonts_unicode", "localisation_unicode", "textures", "sound"})
                CopyData(Path.Combine("data", dir));
        foreach (string name in new[] {"DimoboxVR.ini", "ReShade.ini", "VRonly.ini"})
            Embed(name, "", true);
        foreach (string name in new[] {"OpenXR.txt", "OpenXR-LICENSE.txt", "ReShade-LICENSE.txt"})
            Embed(name, "notices");
        Embed("HRVR_Stereo.fx", "hrvr_fx");
        foreach (string font in new[] {"hr_menu.fnt", "hr_menu_0.a8", "hr_menu_LICENSE.txt"})
            Embed(font, @"assets\fonts");
        Embed("dimobox_xr.nut", @"data\scriptsbin64\gameplay\debug");
#if MOD_LOADER
        Mods();
#endif
        Embed("openxr_loader.dll");
        Embed("DimoboxVR.addon64");
        Embed("DimoboxReduxVR.exe");
        Install("steam_appid.txt", Encoding.ASCII.GetBytes("407810"));
    }

    [STAThread]
    static int Main(string[] args)
    {
        string mode = args.Length == 0 ? "" : args[0];
        try
        {
#if MOD_LOADER
            if (mode == "") mode = "--pc";
            if (args.Length > 1 || (mode != "--pc" && mode != "--vr" && mode != "--check" && mode != "--prepare"))
                throw new ArgumentException("Поддерживаются параметры --pc, --vr, --check и --prepare.");
#else
            if (args.Length > 1 || (mode != "" && mode != "--preview" && mode != "--hands" && mode != "--check" && mode != "--prepare"))
                throw new ArgumentException("Поддерживаются параметры --hands, --preview, --check и --prepare.");
#endif
            Prepare(mode != "--prepare" && mode != "--check");
            if (mode == "--prepare") return 0;
            var start = new ProcessStartInfo(Path.Combine(Game, "DimoboxReduxVR.exe"), mode);
            start.UseShellExecute = false;
#if MOD_LOADER
            start.EnvironmentVariables["DIMOBOX_MODS"] = "1";
#endif
            start.WorkingDirectory = Game;
            using (var launcher = Process.Start(start))
            {
                launcher.WaitForExit();
                return launcher.ExitCode;
            }
        }
        catch (Exception ex)
        {
            string message = ex is WebException
                ? "Не удалось загрузить ReShade 6.8.0 с reshade.me. Проверьте подключение к интернету."
                : "Не удалось подготовить профиль VR.\n\n" + ex.Message;
            Console.Error.WriteLine(message);
            if (mode != "--prepare" && mode != "--check")
                MessageBox.Show(message, Title, MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }
}

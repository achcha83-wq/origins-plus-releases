// The formatting is rough and I'm not going to bother. Pull requests that fix it are welcome; complaints without one help neither me nor the end user.
// Origin Check: what this TV is, read in one go and shown as text and one code to scan (plain text, nothing sent anywhere).
// Started the way the picker's own screen starts (the scene toolkit at the Tizen 4 level, one picture on screen), the
// start every Samsung set has run so far. Every reading is guarded on its own; the drawing check (EGL/GL) runs last, on
// a thread of its own, after the screen is up, and is left out for good once a start ended inside it.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using Tizen.NUI;
using Tizen.NUI.BaseComponents;
using StremioOrigin.Start;
using Path = System.IO.Path;
using Type = System.Type;

namespace OriginCheck
{
    public class Check : NUIApplication
    {
        const string Version = "1.0.1";
        public static void Main(string[] args) { new Check().Run(args); }

        readonly List<string> info = new List<string>();
        volatile List<string> glInfo; volatile bool glDone;
        string dataDir; ImageView shown; int shot; Tizen.NUI.Timer tick;

        protected override void OnCreate()
        {
            base.OnCreate();
            Window w = Window.Instance;
            w.BackgroundColor = Color.Black;
            w.KeyEvent += (o, e) => { if (e.Key.State == Key.StateType.Up && (e.Key.KeyPressedName == "XF86Back" || e.Key.KeyPressedName == "Escape" || e.Key.KeyPressedName == "BackSpace")) Exit(); };
            try { dataDir = Tizen.Applications.Application.Current.DirectoryInfo.Data; } catch { dataDir = Path.GetTempPath(); }
            Collect();
            Show();
            // the drawing check: skipped when a start before ended inside it
            string mark = Path.Combine(dataDir, "gl-check-started");
            if (File.Exists(mark)) { glInfo = new List<string> { "gl: left out (a start before ended inside this check)" }; glDone = true; }
            else
            {
                try { File.WriteAllText(mark, DateTime.UtcNow.ToString("o")); } catch { }
                var t = new Thread(() =>
                {
                    var l = new List<string>();
                    try { Gl.Probe(l); } catch (Exception e) { l.Add("gl: " + e.GetType().Name + " " + e.Message); }
                    try { File.Delete(mark); } catch { }
                    glInfo = l; glDone = true;
                }) { IsBackground = true };
                t.Start();
            }
            DateTime until = DateTime.UtcNow.AddSeconds(10);
            tick = new Tizen.NUI.Timer(250);
            tick.Tick += (s, e) =>
            {
                if (!glDone && DateTime.UtcNow < until) return true;
                if (!glDone) glInfo = new List<string> { "gl: no answer in 10 s" };
                Show(); return false;
            };
            tick.Start();
        }

        // ---- the screen: the lines, and all of it in the code to scan ----
        void Show()
        {
            try
            {
                var all = new List<string>(info); if (glInfo != null) all.AddRange(glInfo); else all.Add("gl: checking");
                string text = "Origin Check " + Version + "\n" + string.Join("\n", all.ToArray());
                byte[] bytes = Encoding.UTF8.GetBytes(text);
                if (bytes.Length > Qr.MaxBytes) { Array.Resize(ref bytes, Qr.MaxBytes); }
                bool[,] qr = null; try { qr = Qr.Encode(bytes); } catch { }
                var lines = new List<KeyValuePair<string, int>>();
                lines.Add(new KeyValuePair<string, int>("Origin Check", 10));
                foreach (string l in all) lines.Add(new KeyValuePair<string, int>(l, 2));
                byte[] png = FailLayout.Make(lines, 1920, 1080, qr).Png();
                string file = Path.Combine(dataDir, "check-" + (shot++ % 2) + ".png");
                File.WriteAllBytes(file, png);
                var v = new ImageView(file) { Size2D = new Size2D(1920, 1080), Position2D = new Position2D(0, 0) };
                Window.Instance.GetDefaultLayer().Add(v);
                if (shown != null) { try { Window.Instance.GetDefaultLayer().Remove(shown); shown.Dispose(); } catch { } }
                shown = v;
            }
            catch (Exception e)
            {   // (the picture could not be made or shown: the toolkit's own text, the first lines only)
                try { Window.Instance.GetDefaultLayer().Add(new TextLabel("Origin Check: " + e.GetType().Name + " " + e.Message) { TextColor = Color.White, PointSize = 20, Position2D = new Position2D(80, 80), Size2D = new Size2D(1760, 60) }); } catch { }
            }
        }

        // ---- the readings, each on its own ----
        void Add(string name, Func<string> read)
        {
            string v;
            try { v = read(); } catch (Exception e) { v = "? " + e.GetType().Name; }
            if (v != null) info.Add(name + ": " + v);
        }

        static string Sys(string key)
        {
            try { string s; if (Tizen.System.Information.TryGetValue<string>(key, out s)) return s; } catch { }
            try { bool b; if (Tizen.System.Information.TryGetValue<bool>(key, out b)) return b ? "yes" : "no"; } catch { }
            try { int i; if (Tizen.System.Information.TryGetValue<int>(key, out i)) return i.ToString(CultureInfo.InvariantCulture); } catch { }
            return "-";
        }

        static string ProcLines(string file, params string[] keys)
        {
            var o = new List<string>(); var seen = new HashSet<string>();
            foreach (string l in File.ReadAllLines(file))
            {
                int c = l.IndexOf(':'); if (c < 0) continue;
                string k = l.Substring(0, c).Trim(), v = l.Substring(c + 1).Trim();
                foreach (string want in keys) if (k == want && seen.Add(k + "=" + v)) o.Add(k + " " + v);
            }
            return string.Join(", ", o.ToArray());
        }

        static string NuiProp(object o, string name)
        {
            if (o == null) return "-";
            PropertyInfo p = o.GetType().GetProperty(name); if (p == null) return "none";
            object v = p.GetValue(o, null); if (v == null) return "null";
            var parts = new List<string>();
            foreach (string f in new[] { "Width", "Height", "X", "Y" }) { PropertyInfo q = v.GetType().GetProperty(f); if (q != null) parts.Add(Convert.ToString(q.GetValue(v, null), CultureInfo.InvariantCulture)); }
            return parts.Count > 0 ? string.Join("x", parts.ToArray()) : v.ToString();
        }

        static string HasType(string name) { try { return Type.GetType(name, false) != null ? "yes" : "no"; } catch { return "no"; } }

        void Collect()
        {
            Add("tizen", () => Sys("http://tizen.org/feature/platform.version"));
            Add("model", () => Sys("http://tizen.org/system/model_name"));
            Add("build", () => Sys("http://tizen.org/system/build.string") + " / " + Sys("http://tizen.org/system/build.date"));
            Add("screen", () => Sys("http://tizen.org/feature/screen.width") + "x" + Sys("http://tizen.org/feature/screen.height") + " dpi " + Sys("http://tizen.org/feature/screen.dpi"));
            Add("window", () => NuiProp(Window.Instance, "WindowSize") + " size " + NuiProp(Window.Instance, "Size") + " dpi " + NuiProp(Window.Instance, "Dpi"));
            Add("gles", () => "2.0 " + Sys("http://tizen.org/feature/opengles.version.2_0") + ", 3.0 " + Sys("http://tizen.org/feature/opengles.version.3_0") + ", 3.1 " + Sys("http://tizen.org/feature/opengles.version.3_1"));
            Add("cpu arch", () => "armv7 " + Sys("http://tizen.org/feature/platform.core.cpu.arch.armv7") + ", armv8 " + Sys("http://tizen.org/feature/platform.core.cpu.arch.armv8") + ", aarch64 " + Sys("http://tizen.org/feature/platform.core.cpu.arch.aarch64") + ", fpu " + Sys("http://tizen.org/feature/platform.core.fpu.arch.vfpv3") + "/" + Sys("http://tizen.org/feature/platform.core.fpu.arch.vfpv4"));
            Add("cpu", () => Environment.ProcessorCount + " cores, " + ProcLines("/proc/cpuinfo", "Hardware", "CPU implementer", "CPU architecture", "CPU part", "CPU revision"));
            Add("cpu features", () => ProcLines("/proc/cpuinfo", "Features"));
            Add("memory", () => ProcLines("/proc/meminfo", "MemTotal", "MemAvailable", "SwapTotal", "CmaTotal", "CmaFree"));
            Add("kernel", () => { string v = File.ReadAllText("/proc/version").Trim(); int p = v.IndexOf(" ("); return p > 0 ? v.Substring(0, p) : v; });
            Add("libc", () => Marshal.PtrToStringAnsi(Native.gnu_get_libc_version()));
            Add(".net", () => RuntimeInformation.FrameworkDescription + ", " + RuntimeInformation.ProcessArchitecture + " process, " + RuntimeInformation.OSArchitecture + " os");
            Add("stack", () => { foreach (string l in File.ReadAllLines("/proc/self/limits")) if (l.StartsWith("Max stack size")) return string.Join(" ", l.Substring(14).Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries)); return "-"; });
            Add("nui", () => typeof(Window).Assembly.GetName().Version.ToString());
            Add("nui types", () => "GLView " + HasType("Tizen.NUI.BaseComponents.GLView, Tizen.NUI") + ", GLWindow " + HasType("Tizen.NUI.GLWindow, Tizen.NUI") + ", TVGLApplication " + HasType("Tizen.TV.NUI.GLApplication.TVGLApplication, Tizen.TV.NUI.GLApplication"));
            Add("multimedia", () =>
            {
                Type d = Type.GetType("Tizen.Multimedia.Display, Tizen.Multimedia", false); if (d == null) return "no Display";
                return "Display(NUI window) " + (d.GetConstructor(new[] { typeof(Window) }) != null ? "yes" : "no") + ", " + d.Assembly.GetName().Version;
            });
            Add("locale", () => CultureInfo.CurrentCulture.Name + " / LANG " + (Environment.GetEnvironmentVariable("LANG") ?? "-") + " / decimal '" + CultureInfo.CurrentCulture.NumberFormat.NumberDecimalSeparator + "'");
            Add("storage", () => { var d = new DriveInfo(dataDir); return (d.AvailableFreeSpace >> 20) + " MB free of " + (d.TotalSize >> 20) + " (the apps' own space)"; });
            Add("libs", () => Native.Libs("libEGL.so.1", "libEGL.so", "libGLESv2.so.2", "libGLESv2.so", "libcapi-media-player.so.0", "libecore_wl2.so.1", "libecore_wayland.so.1", "libecore_imf.so.1",
                                          "libelementary.so.1", "libcurl.so.4", "libcurl.so.5", "libssl.so.1.0.0", "libssl.so.1.1", "libssl.so.3", "libcrypto.so.1.0.0", "libcrypto.so.1.1", "libcrypto.so.3", "libz.so.1", "libdl.so.2"));
            Add("player", () => Native.Syms("libcapi-media-player.so.0", "player_set_ecore_wl_display", "player_set_display", "player_set_video_roi_area", "player_set_display_roi_area", "player_set_roi_area"));
            Add("wayland", () => Native.Syms("libecore_wl2.so.1", "ecore_wl2_window_find", "ecore_wl2_window_keygrab_set") + " / " + Native.Syms("libecore_wayland.so.1", "ecore_wl_window_find"));
            Add("memfd", () => { int fd = Native.syscall(385, "check", 0); if (fd >= 0) { Native.close(fd); return "yes"; } return "no (" + Marshal.GetLastWin32Error() + ")"; });
            Add("Origins+", () =>
            {
                try { var p = Tizen.Applications.PackageManager.GetPackage("StrOrigTV1"); return p == null ? "not installed" : p.Version + " installed (" + p.InstalledStorageType + ")"; }
                catch (Exception e) { return "? " + e.GetType().Name; }
            });
            // its own trace and log, where the TV lets one app read another's (most do not: then "no access")
            Add("its trace", () => Peek("start-trace.log", 8, null));
            Add("its log", () => Peek("applog.log", 6, "[crash]"));
        }

        static string Peek(string name, int last, string alsoWith)
        {
            foreach (string root in new[] { "/opt/usr/home/owner/apps_rw/StrOrigTV1/data", "/home/owner/apps_rw/StrOrigTV1/data" })
            {
                string f = Path.Combine(root, name);
                try
                {
                    if (!File.Exists(f)) continue;
                    var all = File.ReadAllLines(f); var o = new List<string>();
                    if (alsoWith != null) foreach (string l in all) if (l.StartsWith(alsoWith) && o.Count < 4) o.Add(l.Length > 160 ? l.Substring(0, 160) : l);
                    for (int i = Math.Max(0, all.Length - last); i < all.Length; i++)
                    {
                        string l = System.Text.RegularExpressions.Regex.Replace(all[i], @"([a-zA-Z][a-zA-Z0-9+.-]*://[^/\s?#]+)[^\s]*", "$1/..");
                        o.Add(l.Length > 140 ? l.Substring(0, 140) : l);
                    }
                    return "\n  " + string.Join("\n  ", o.ToArray());
                }
                catch (UnauthorizedAccessException) { return "no access"; }
                catch (Exception e) { return "? " + e.GetType().Name; }
            }
            return "not found";
        }
    }

    static class Native
    {
        [DllImport("libc.so.6")] public static extern IntPtr gnu_get_libc_version();
        [DllImport("libc.so.6", SetLastError = true)] public static extern int syscall(int number, string name, int flags);
        [DllImport("libc.so.6")] public static extern int close(int fd);
        [DllImport("libdl.so.2")] public static extern IntPtr dlopen(string file, int mode);
        [DllImport("libdl.so.2")] public static extern IntPtr dlsym(IntPtr handle, string name);
        const int RTLD_LAZY = 1;

        public static string Libs(params string[] names)
        {
            var o = new List<string>();
            foreach (string n in names) { IntPtr h = IntPtr.Zero; try { h = dlopen(n, RTLD_LAZY); } catch { } o.Add((h != IntPtr.Zero ? "+" : "-") + n.Replace(".so", "")); }
            return string.Join(" ", o.ToArray());
        }
        public static string Syms(string lib, params string[] names)
        {
            IntPtr h = IntPtr.Zero; try { h = dlopen(lib, RTLD_LAZY); } catch { }
            if (h == IntPtr.Zero) return "no " + lib;
            var o = new List<string>();
            foreach (string n in names) o.Add((dlsym(h, n) != IntPtr.Zero ? "+" : "-") + n);
            return string.Join(" ", o.ToArray());
        }
        public static T Fn<T>(IntPtr h, string name) where T : class
        {
            IntPtr p = dlsym(h, name); return p == IntPtr.Zero ? null : Marshal.GetDelegateForFunctionPointer(p, typeof(T)) as T;
        }
    }

    // EGL and GL as this TV has them: a 16x16 off-screen surface of its own, its context current on this thread only
    static class Gl
    {
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate IntPtr GetDisplay(IntPtr native);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate uint Initialize(IntPtr dpy, out int major, out int minor);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate IntPtr QueryString(IntPtr dpy, int name);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate uint BindApi(int api);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate uint ChooseConfig(IntPtr dpy, int[] attribs, IntPtr[] configs, int size, out int num);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate uint GetConfigs(IntPtr dpy, IntPtr[] configs, int size, out int num);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate IntPtr CreatePbuffer(IntPtr dpy, IntPtr config, int[] attribs);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate IntPtr CreateContext(IntPtr dpy, IntPtr config, IntPtr share, int[] attribs);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate uint MakeCurrent(IntPtr dpy, IntPtr draw, IntPtr read, IntPtr ctx);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate uint Destroy(IntPtr dpy, IntPtr what);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate int GetError();
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate IntPtr GetString(int name);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate void GetIntegerv(int name, int[] v);

        static string S(IntPtr p) { return p == IntPtr.Zero ? "-" : Marshal.PtrToStringAnsi(p); }
        static string Pick(string all, params string[] want)
        {
            var have = new HashSet<string>((all ?? "").Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries));
            var o = new List<string>(); foreach (string w in want) o.Add((have.Contains(w) ? "+" : "-") + w);
            return have.Count + " total; " + string.Join(" ", o.ToArray());
        }

        public static void Probe(List<string> o)
        {
            IntPtr egl = Native.dlopen("libEGL.so.1", 1); string eglName = "libEGL.so.1";
            if (egl == IntPtr.Zero) { egl = Native.dlopen("libEGL.so", 1); eglName = "libEGL.so"; }
            IntPtr gles = Native.dlopen("libGLESv2.so.2", 1); if (gles == IntPtr.Zero) gles = Native.dlopen("libGLESv2.so", 1);
            if (egl == IntPtr.Zero || gles == IntPtr.Zero) { o.Add("gl: no " + (egl == IntPtr.Zero ? "EGL" : "GLES") + " library"); return; }
            var getDisplay = Native.Fn<GetDisplay>(egl, "eglGetDisplay"); var init = Native.Fn<Initialize>(egl, "eglInitialize"); var query = Native.Fn<QueryString>(egl, "eglQueryString");
            var bind = Native.Fn<BindApi>(egl, "eglBindAPI"); var choose = Native.Fn<ChooseConfig>(egl, "eglChooseConfig"); var configs = Native.Fn<GetConfigs>(egl, "eglGetConfigs");
            var pbuf = Native.Fn<CreatePbuffer>(egl, "eglCreatePbufferSurface"); var mkctx = Native.Fn<CreateContext>(egl, "eglCreateContext"); var current = Native.Fn<MakeCurrent>(egl, "eglMakeCurrent");
            var dctx = Native.Fn<Destroy>(egl, "eglDestroyContext"); var dsurf = Native.Fn<Destroy>(egl, "eglDestroySurface"); var err = Native.Fn<GetError>(egl, "eglGetError");
            var gstr = Native.Fn<GetString>(gles, "glGetString"); var gint = Native.Fn<GetIntegerv>(gles, "glGetIntegerv");
            IntPtr dpy = getDisplay(IntPtr.Zero);
            int maj, min; if (dpy == IntPtr.Zero || init(dpy, out maj, out min) == 0) { o.Add("egl: no display (" + eglName + ", 0x" + err().ToString("x") + ")"); return; }
            o.Add("egl: " + maj + "." + min + " " + S(query(dpy, 0x3053)) + " / " + S(query(dpy, 0x3054)) + " / apis " + S(query(dpy, 0x308D)));
            o.Add("egl ext: " + Pick(S(query(dpy, 0x3055)), "EGL_KHR_image_base", "EGL_TIZEN_image_native_surface", "EGL_KHR_fence_sync", "EGL_EXT_buffer_age", "EGL_KHR_partial_update", "EGL_WL_bind_wayland_display", "EGL_KHR_surfaceless_context", "EGL_EXT_swap_buffers_with_damage"));
            int nAll; configs(dpy, null, 0, out nAll);
            bind(0x30A0);
            var cfg = new IntPtr[1]; int n;
            if (choose(dpy, new[] { 0x3033, 0x1, 0x3040, 0x4, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3038 }, cfg, 1, out n) == 0 || n < 1)
            { o.Add("egl: " + nAll + " configs, none RGBA8888 off-screen (0x" + err().ToString("x") + ")"); return; }
            IntPtr surf = pbuf(dpy, cfg[0], new[] { 0x3057, 16, 0x3056, 16, 0x3038 });
            IntPtr ctx = mkctx(dpy, cfg[0], IntPtr.Zero, new[] { 0x3098, 2, 0x3038 });
            if (surf == IntPtr.Zero || ctx == IntPtr.Zero || current(dpy, surf, surf, ctx) == 0) { o.Add("egl: " + nAll + " configs; no context of its own (0x" + err().ToString("x") + ")"); return; }
            try
            {
                o.Add("gl: " + S(gstr(0x1F00)) + " / " + S(gstr(0x1F01)) + " / " + S(gstr(0x1F02)) + " / " + S(gstr(0x8B8C)));
                var v = new int[2]; var lim = new List<string>();
                gint(0x0D33, v); lim.Add("texture " + v[0]); gint(0x84E8, v); lim.Add("renderbuffer " + v[0]); v[1] = 0; gint(0x0D3A, v); lim.Add("viewport " + v[0] + "x" + v[1]);
                gint(0x8872, v); lim.Add("units " + v[0]); gint(0x8869, v); lim.Add("attribs " + v[0]);
                o.Add("gl max: " + string.Join(", ", lim.ToArray()) + "; " + nAll + " egl configs");
                o.Add("gl ext: " + Pick(S(gstr(0x1F03)), "GL_OES_EGL_image_external", "GL_EXT_texture_format_BGRA8888", "GL_OES_texture_npot", "GL_OES_vertex_array_object", "GL_OES_packed_depth_stencil", "GL_OES_depth24", "GL_EXT_unpack_subimage", "GL_OES_rgb8_rgba8", "GL_EXT_texture_rg", "GL_KHR_debug"));
            }
            finally
            {
                current(dpy, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero); dctx(dpy, ctx); dsurf(dpy, surf);   // (never eglTerminate: the toolkit draws with the same display)
            }
        }
    }
}

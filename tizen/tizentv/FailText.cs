// The formatting is rough and I'm not going to bother. Pull requests that fix it are welcome; complaints without one help neither me nor the end user.
// A failed start's screen in host A's own drawing window, with nothing but clears of small rectangles: no toolkit, no
// font, no shader and none of the app's library (which may be what failed). Where the TV can show the app's window,
// it can show this. (A separate toolkit window for the error stayed invisible on a Tizen 5.5 TV: a black screen.)
// The screen itself is laid out by FailLayout, the same for the picker and every host.
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using StremioOrigin.Start;

namespace StremioOrigin
{
    static class FailText
    {
        static void glClearColor(float r, float g, float b, float a) { Gles.ClearColor(r, g, b, a); }
        static void glClear(uint mask) { Gles.Clear(mask); }
        static void glEnable(uint cap) { Gles.Enable(cap); }
        static void glDisable(uint cap) { Gles.Disable(cap); }
        static void glScissor(int x, int y, int w, int h) { Gles.Scissor(x, y, w, h); }
        const uint GL_COLOR_BUFFER_BIT = 0x4000, GL_SCISSOR_TEST = 0x0C11;

        static FailLayout f;

        public static void Show(IList<KeyValuePair<string, int>> lines, int W, int H, bool[,] qr) { f = FailLayout.Make(lines, W, H, qr); }

        // every frame, with the drawing window's context current: black, the text in white, the code's square and its dark modules
        public static void Draw(int H)
        {
            glDisable(GL_SCISSOR_TEST);
            glClearColor(0f, 0f, 0f, 1f); glClear(GL_COLOR_BUFFER_BIT);
            if (f == null) return;
            glEnable(GL_SCISSOR_TEST);
            glClearColor(1f, 1f, 1f, 1f);
            int[] r = f.Light;
            for (int i = 0; i + 3 < r.Length; i += 4) { glScissor(r[i], H - r[i + 1] - r[i + 3], r[i + 2], r[i + 3]); glClear(GL_COLOR_BUFFER_BIT); }
            if (f.QSide > 0 && f.Dark != null)
            {
                glScissor(f.Qx, H - f.Qy - f.QSide, f.QSide, f.QSide); glClear(GL_COLOR_BUFFER_BIT);
                glClearColor(0f, 0f, 0f, 1f);
                int[] d = f.Dark;
                for (int i = 0; i + 3 < d.Length; i += 4) { glScissor(d[i], H - d[i + 1] - d[i + 3], d[i + 2], d[i + 3]); glClear(GL_COLOR_BUFFER_BIT); }
            }
            glDisable(GL_SCISSOR_TEST);
        }
    }

    // GLES by name, the versioned file first (as the app's library links it), the plain one after: a set with only one
    // of the two still draws the failure screen
    static class Gles
    {
        [DllImport("libdl.so.2")] static extern IntPtr dlopen(string path, int flags);
        [DllImport("libdl.so.2")] static extern IntPtr dlsym(IntPtr h, string name);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate void F4(float a, float b, float c, float d);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate void U1(uint v);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate void I4(int a, int b, int c, int d);
        static IntPtr lib;
        static F4 cc; static U1 cl, en, di; static I4 sc;
        static T Fn<T>(string name) where T : class
        {
            if (lib == IntPtr.Zero) { lib = dlopen("libGLESv2.so.2", 0x101); if (lib == IntPtr.Zero) lib = dlopen("libGLESv2.so", 0x101); }
            IntPtr p = lib == IntPtr.Zero ? IntPtr.Zero : dlsym(lib, name);
            if (p == IntPtr.Zero) throw new EntryPointNotFoundException(name);
            return Marshal.GetDelegateForFunctionPointer(p, typeof(T)) as T;
        }
        public static void ClearColor(float r, float g, float b, float a) { (cc ?? (cc = Fn<F4>("glClearColor")))(r, g, b, a); }
        public static void Clear(uint m) { (cl ?? (cl = Fn<U1>("glClear")))(m); }
        public static void Enable(uint c) { (en ?? (en = Fn<U1>("glEnable")))(c); }
        public static void Disable(uint c) { (di ?? (di = Fn<U1>("glDisable")))(c); }
        public static void Scissor(int x, int y, int w, int h) { (sc ?? (sc = Fn<I4>("glScissor")))(x, y, w, h); }
    }
}

// The formatting is rough and I'm not going to bother. Pull requests that fix it are welcome; complaints without one help neither me nor the end user.
// The end of the app's own log (data/applog.log) as the start before left it, read by a host before the app runs again:
// whether that start crashed (the app's crash handler writes "[crash] ..." lines), how long it ran, and its last lines,
// shortened for the failure screen (times to the second, web addresses cut to their host, long lines cut).
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;

namespace StremioOrigin.Start
{
    public static class LastLog
    {
        public sealed class Info
        {
            public bool Crashed;                          // "[crash]" lines after the start's first line
            public double RanSec = -1;                    // from its first line to its last timed line (-1: unknown)
            public List<string> Crash = new List<string>();   // the crash's own lines: signal, where, stack, the app's libraries
            public List<string> Tail = new List<string>();    // its last lines, shortened
        }

        static readonly Regex Url = new Regex(@"([a-zA-Z][a-zA-Z0-9+.-]*://[^/\s?#]+)[^\s]*", RegexOptions.CultureInvariant);
        static readonly Regex Stamp = new Regex(@"^(\d{4})-(\d\d)-(\d\d)T(\d\d):(\d\d):(\d\d)(?:\.\d+)?Z\s?", RegexOptions.CultureInvariant);

        public static Info Read(string dataDir, int tailLines)
        {
            var r = new Info();
            string file = Path.Combine(dataDir, "applog.log");
            if (!File.Exists(file)) return r;
            string text;
            using (var f = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
            {
                long from = Math.Max(0, f.Length - 64 * 1024); f.Seek(from, SeekOrigin.Begin);
                var b = new byte[f.Length - from]; int got = 0, n;
                while (got < b.Length && (n = f.Read(b, got, b.Length - got)) > 0) got += n;
                text = Encoding.UTF8.GetString(b, 0, got);
            }
            string[] lines = text.Replace("\r", "").Split('\n');
            // the start before: from its last "[start] " line on (the current start has written nothing yet)
            int at = -1;
            for (int i = lines.Length - 1; i >= 0; i--) if (lines[i].Contains("[start] ")) { at = i; break; }
            if (at < 0) at = Math.Max(0, lines.Length - 200);
            // (its first line: the "[start]" lines come in a row at the start; go back over them)
            while (at > 0 && lines[at - 1].Contains("[start] ")) at--;
            DateTime? first = null, last = null;
            var rest = new List<string>();
            for (int i = at; i < lines.Length; i++)
            {
                string l = lines[i]; if (l.Length == 0) continue;
                if (l.StartsWith("[crash]"))
                {
                    r.Crashed = true;
                    if (l.StartsWith("[crash] signal") || l.StartsWith("[crash] version") || l.StartsWith("[crash] stack") || l.Contains("stremioorigin") || l.Contains("libsb"))
                        r.Crash.Add(Short(l, 400));
                    continue;
                }
                var m = Stamp.Match(l);
                if (m.Success)
                {
                    try
                    {
                        var t = new DateTime(int.Parse(m.Groups[1].Value, CultureInfo.InvariantCulture), int.Parse(m.Groups[2].Value, CultureInfo.InvariantCulture), int.Parse(m.Groups[3].Value, CultureInfo.InvariantCulture),
                                             int.Parse(m.Groups[4].Value, CultureInfo.InvariantCulture), int.Parse(m.Groups[5].Value, CultureInfo.InvariantCulture), int.Parse(m.Groups[6].Value, CultureInfo.InvariantCulture), DateTimeKind.Utc);
                        if (first == null) first = t; last = t;
                    }
                    catch { }
                    l = m.Groups[4].Value + ":" + m.Groups[5].Value + ":" + m.Groups[6].Value + " " + l.Substring(m.Length);
                }
                rest.Add(Short(l, 110));
            }
            if (first != null && last != null) r.RanSec = (last.Value - first.Value).TotalSeconds;
            for (int i = Math.Max(0, rest.Count - tailLines); i < rest.Count; i++) r.Tail.Add(rest[i]);
            return r;
        }

        static string Short(string l, int max)
        {
            l = Url.Replace(l, "$1/..");
            return l.Length > max ? l.Substring(0, max) : l;
        }
    }
}

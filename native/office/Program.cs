using System;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace Wangzai.Office
{
    internal static class Program
    {
        [DllImport("user32.dll")]
        private static extern bool SetProcessDpiAwarenessContext(IntPtr context);

        [STAThread]
        public static int Main(string[] args)
        {
            if (args.Length == 1 && args[0] == "--self-test")
            {
                int code = ModelSelfTest.Run();
                if (code != 0) return code;
                code = MemorySelfTest.Run();
                return code == 0 ? CompanionSelfTest.Run() : code;
            }

            bool test = args.Length == 1 && args[0] == "--ui-test";
            long owner = 0;
            if (!test && (args.Length != 2 || args[0] != "--parent" ||
                !long.TryParse(args[1], NumberStyles.None, CultureInfo.InvariantCulture, out owner) || owner == 0))
                return 2;
            try { SetProcessDpiAwarenessContext(new IntPtr(-4)); }
            catch (EntryPointNotFoundException) { }
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            AppDomain.CurrentDomain.UnhandledException += (s, e) => OfficeWindow.Report(e.ExceptionObject as Exception);
            Application.ThreadException += (s, e) => OfficeWindow.Report(e.Exception);
            using (var host = new OfficeWindow(new IntPtr(owner), test))
            using (var context = new ApplicationContext())
            {
                host.FormClosed += (s, e) => context.ExitThread();
                if (!host.Start()) return 2;
                // Application.Run(form) would steal focus on every pet startup.
                Application.Run(context);
                return host.ExitCode;
            }
        }
    }
}

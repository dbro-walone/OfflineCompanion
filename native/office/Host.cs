using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Windows.Forms;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;
using Newtonsoft.Json;
using Newtonsoft.Json.Linq;

namespace Wangzai.Office
{
    internal sealed class OfficeWindow : Form
    {
        private const int FromPet = 0x8350, ToPet = 0x8351, Hotkey = 0x0312;
        private const string Page = "https://office.wangzai.invalid/office.html";
        [StructLayout(LayoutKind.Sequential)]
        private struct Rect { public int Left, Top, Right, Bottom; }
        [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
        [DllImport("user32.dll")] private static extern bool GetWindowRect(IntPtr hwnd, out Rect rect);
        [DllImport("user32.dll")] private static extern bool PostMessage(IntPtr hwnd, int msg, IntPtr w, IntPtr l);
        [DllImport("user32.dll")] private static extern bool RegisterHotKey(IntPtr hwnd, int id, uint mods, uint key);
        [DllImport("user32.dll")] private static extern bool UnregisterHotKey(IntPtr hwnd, int id);
        [DllImport("user32.dll")] private static extern bool ReleaseCapture();
        [DllImport("user32.dll")] private static extern IntPtr SendMessage(IntPtr hwnd, int msg, IntPtr w, IntPtr l);
        [DllImport("user32.dll")] private static extern uint GetDpiForWindow(IntPtr hwnd);

        private readonly IntPtr parent;
        private readonly bool test;
        private readonly Timer timer = new Timer { Interval = 1000 };
        private readonly WebView2 browser = new WebView2 { Dock = DockStyle.Fill, AllowExternalDrop = false };
        private readonly Label status = new Label
        {
            Dock = DockStyle.Fill, TextAlign = ContentAlignment.MiddleCenter,
            Text = "旺仔正在准备办公浮窗…", Padding = new Padding(25)
        };
        private readonly ModelBridge model;
        private ReminderBalloon balloon, focus;
        private bool pinned;
        private string progress = "";
        private JObject pending, reminder;
        private uint parentPid;
        private int ticks;
        private bool started, registered, ready, closing, failed;
        public int ExitCode { get; private set; }

        internal OfficeWindow(IntPtr hwnd, bool smoke)
        {
            parent = hwnd;
            test = smoke;
            ExitCode = test ? 1 : 0;
            Text = "旺仔 · 正在加载快捷办公";
            ShowInTaskbar = false;
            TopMost = true;
            AutoScaleMode = AutoScaleMode.None;
            StartPosition = FormStartPosition.Manual;
            FormBorderStyle = FormBorderStyle.None;
            BackColor = Color.White;
            ForeColor = Color.FromArgb(39, 62, 87);
            Controls.Add(browser);
            Controls.Add(status);
            status.BringToFront();
            status.Click += (s, e) => Hide();
            model = new ModelBridge(Post, test ? Path.Combine(Path.GetTempPath(), Guid.NewGuid().ToString("N"), "test.dat") : null);
            Deactivate += (s, e) => { if (!test && !closing && !pinned && Visible) Hide(); };
            VisibleChanged += (s, e) =>
            {
                if (closing || test) return;
                if (!Visible && reminder != null) Remind(reminder);
                else UpdateFocus();
            };
        }

        internal bool Start()
        {
            if (!test && GetWindowThreadProcessId(parent, out parentPid) == 0) return false;
            IntPtr window = Handle;
            started = true;
            if (!test)
            {
                registered = RegisterHotKey(window, 1, 0x4001, (uint)Keys.W); // Alt + W, no repeats
                if (!PostMessage(parent, ToPet, IntPtr.Zero, window)) return false;
            }
            timer.Tick += OnTick;
            timer.Start();
            BeginInvoke((Action)LoadPanel);
            return true;
        }

        private void OnTick(object sender, EventArgs args)
        {
            if (test)
            {
                if (++ticks > 25) Shutdown();
                return;
            }
            if (GetWindowThreadProcessId(parent, out uint pid) == 0 || pid != parentPid)
            {
                Shutdown();
                return;
            }
            // An absolute-time check also runs while Chromium throttles hidden pages.
            if (ready) Post(new JObject { ["type"] = "tick" });
            else if (!failed && ++ticks == 30) Fail("办公浮窗加载超时，请重启旺仔。");
        }

        private static string ScriptHash(string source)
        {
            // The HTML parser normalizes CRLF/CR before checking inline script hashes.
            const string start = "<script>";
            int from = source.IndexOf(start, StringComparison.Ordinal);
            int to = source.IndexOf("</script>", StringComparison.Ordinal);
            if (from < 0 || to <= from + start.Length ||
                source.LastIndexOf(start, StringComparison.Ordinal) != from)
                throw new InvalidDataException("Expected one inline office script");
            from += start.Length;
            byte[] script = Encoding.UTF8.GetBytes(source.Substring(from, to - from));
            using (var sha = SHA256.Create())
                return Convert.ToBase64String(sha.ComputeHash(script));
        }

        private async void LoadPanel()
        {
            try
            {
                string profile = test ? Path.Combine(Path.GetTempPath(), "Wangzai-UI-" + Guid.NewGuid().ToString("N"))
                    : Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                                   "Wangzai", "Office", "Browser");
                string file = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "office.html");
                var source = File.ReadAllText(file, new UTF8Encoding(false, true)).Replace("\r\n", "\n").Replace('\r', '\n');
                var hash = ScriptHash(source);
                var html = Encoding.UTF8.GetBytes(source);
                var env = await CoreWebView2Environment.CreateAsync(null, profile);
                if (closing) return;
                _ = browser.Handle;
                await browser.EnsureCoreWebView2Async(env);
                if (closing) return;
                var core = browser.CoreWebView2;
                core.Settings.AreDevToolsEnabled = false;
                core.Settings.AreHostObjectsAllowed = false;
                core.Settings.AreDefaultContextMenusEnabled = false;
                core.Settings.AreBrowserAcceleratorKeysEnabled = false;
                core.Settings.IsStatusBarEnabled = false;
                core.Settings.IsZoomControlEnabled = false;
                core.Settings.IsPasswordAutosaveEnabled = false;
                core.Settings.IsGeneralAutofillEnabled = false;
                core.Settings.IsBuiltInErrorPageEnabled = false;
                core.NavigationStarting += (s, e) => e.Cancel = e.Uri != Page;
                core.NewWindowRequested += (s, e) => e.Handled = true;
                core.PermissionRequested += (s, e) => e.State = CoreWebView2PermissionState.Deny;
                core.DownloadStarting += (s, e) => e.Cancel = true;
                core.ProcessFailed += (s, e) => Fail("办公浮窗已停止，请重启旺仔。");
                // Supply a single document from memory under a stable, isolated origin.
                // No directory mapping, loopback server, filesystem or external requests.
                core.AddWebResourceRequestedFilter("*", CoreWebView2WebResourceContext.All);
                core.WebResourceRequested += (s, e) =>
                {
                    bool allow = e.Request.Uri == Page && e.Request.Method == "GET"
                        && e.ResourceContext == CoreWebView2WebResourceContext.Document;
                    e.Response = allow ? env.CreateWebResourceResponse(new MemoryStream(html, false), 200, "OK",
                        "Content-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\n" +
                        "Content-Security-Policy: default-src 'none'; img-src data:; style-src 'unsafe-inline'; " +
                        "script-src 'sha256-" + hash + "'; form-action 'none'; base-uri 'none'; frame-ancestors 'none'")
                        : env.CreateWebResourceResponse(null, 403, "Forbidden", "");
                };
                core.WebMessageReceived += Receive;
                core.Navigate(Page);
            }
            catch (WebView2RuntimeNotFoundException)
            {
                Fail("请先安装 Microsoft Edge WebView2 运行时，再重启旺仔。");
            }
            catch (Exception ex)
            {
                Fail("办公浮窗加载失败，请完整解压安装包并检查 WebView2 运行时。" + Environment.NewLine + ex.GetType().Name);
            }
        }

        private void Fail(string message)
        {
            if (closing || failed) return;
            failed = true;
            ready = false;
            status.Text = message + "\r\n\r\n点击此处收起";
            status.Visible = true;
            status.BringToFront();
            if (test) { Console.Error.WriteLine(message); BeginInvoke((Action)Shutdown); }
        }

        private void Post(JObject value)
        {
            if (closing || !IsHandleCreated) return;
            if (InvokeRequired)
            {
                try { BeginInvoke((Action)(() => Post(value))); }
                catch (InvalidOperationException) { }
                return;
            }
            if (!ready) return;
            try { browser.CoreWebView2.PostWebMessageAsJson(value.ToString(Formatting.None)); }
            catch (InvalidOperationException) { Fail("请重启旺仔以恢复办公浮窗。"); }
            catch (COMException) { Fail("办公浮窗通信中断，请重启旺仔。"); }
        }

        private void Receive(object sender, CoreWebView2WebMessageReceivedEventArgs e)
        {
            if (closing || failed || e.Source != Page) return;
            JObject msg;
            try
            {
                using (var reader = new JsonTextReader(new StringReader(e.WebMessageAsJson))
                    { DateParseHandling = DateParseHandling.None, MaxDepth = 32 })
                    msg = JObject.Load(reader);
            }
            catch (JsonException) { return; }
            if (msg["type"]?.Type != JTokenType.String) return;
            string type = (string)msg["type"];
            if (type == "ready")
            {
                ready = true;
                Text = "旺仔 · 快捷办公";
                status.Visible = false;
                if (pending != null) { Post(pending); pending = null; }
                if (Visible) browser.Focus();
                if (test) BeginInvoke((Action)CheckPage);
                return;
            }
            if (!ready) return;
            switch (type)
            {
                case "hide": Hide(); break;
                case "drag":
                    if (Visible && (Control.MouseButtons & System.Windows.Forms.MouseButtons.Left) != 0)
                        BeginInvoke((Action)(() =>
                        {
                            if (closing || !Visible) return;
                            ReleaseCapture();
                            SendMessage(Handle, 0x00A1, (IntPtr)2, IntPtr.Zero); // WM_NCLBUTTONDOWN / HTCAPTION
                        }));
                    break;
                case "motion":
                    if (!test && int.TryParse(msg["code"]?.ToString(), out int code) && code >= 1 && code <= 6)
                        PostMessage(parent, ToPet, (IntPtr)code, Handle);
                    break;
                case "pin": pinned = msg["value"]?.Type == JTokenType.Boolean && (bool)msg["value"]; break;
                case "focus":
                    string time = msg["text"]?.ToString();
                    bool paused = msg["paused"]?.Type == JTokenType.Boolean && (bool)msg["paused"];
                    progress = string.IsNullOrWhiteSpace(time) ? "" : (paused ? "已暂停  " : "专注  ") + time;
                    UpdateFocus();
                    break;
                case "notify":
                    reminder = msg;
                    if (!Visible && !test) Remind(msg);
                    break;
                case "notify.clear":
                    reminder = null;
                    balloon?.Hide();
                    UpdateFocus();
                    break;
                default: model.Handle(msg); break;
            }
        }

        private async void CheckPage()
        {
            try
            {
                Open("home");
                string ok = await browser.ExecuteScriptAsync(
                    "!!document.querySelector('#office textarea#quick') && !!window.chrome.webview && !!window.localStorage");
                if (closing) return;
                Hide();
                if (ok == "true") ExitCode = 0;
            }
            catch (Exception ex) { Console.Error.WriteLine(ex.GetType().Name); }
            if (!closing) Shutdown();
        }

        protected override void WndProc(ref Message m)
        {
            if (started && !closing && (m.Msg == FromPet || (m.Msg == Hotkey && m.WParam == (IntPtr)1)))
            {
                int cmd = m.Msg == Hotkey ? 1 : unchecked((int)m.WParam.ToInt64());
                if (cmd == 3) Shutdown();
                else if (cmd == 1 && Visible) Hide();
                else if (cmd == 2) Open("address");
                else if (cmd == 1 || cmd == 4) Open("home");
                return;
            }
            base.WndProc(ref m);
        }

        private void Open(string page, JToken id = null)
        {
            balloon?.Hide();
            if (!Visible)
            {
                Position(this, 474, 606, 23);
                Show();
            }
            Activate();
            pending = new JObject { ["type"] = "open", ["page"] = page, ["hotkey"] = registered };
            if (id != null) pending["id"] = id;
            if (ready) { Post(pending); pending = null; browser.Focus(); }
        }

        private void Remind(JObject msg)
        {
            focus?.Hide();
            if (balloon == null) balloon = new ReminderBalloon();
            Position(balloon, 312, 114, 17);
            balloon.Display(msg["title"]?.ToString(), msg["text"]?.ToString(), () => Open("alert", msg["id"]));
        }

        private void UpdateFocus()
        {
            if (test || Visible || balloon?.Visible == true || string.IsNullOrEmpty(progress))
            {
                focus?.Hide();
                return;
            }
            if (focus == null) focus = new ReminderBalloon();
            Position(focus, 158, 44, 20);
            focus.Progress(progress, () => Open("focus"));
        }

        private void Position(Form form, int width, int height, int radius)
        {
            var area = Screen.FromHandle(parent).WorkingArea;
            if (!GetWindowRect(parent, out var pet))
            {
                pet.Right = pet.Left = area.Right;
                pet.Top = pet.Bottom = area.Bottom;
            }
            uint dpi = 96;
            try { dpi = GetDpiForWindow(parent); } catch (EntryPointNotFoundException) { }
            if (dpi == 0) dpi = 96;
            int Scale(int n) => (int)Math.Round(n * dpi / 96.0);
            int gap = Scale(10);
            int w = Math.Min(Scale(width), area.Width), h = Math.Min(Scale(height), area.Height);
            int x = pet.Left - w - gap;
            if (x < area.Left && pet.Right + w + gap <= area.Right) x = pet.Right + gap;
            int y = pet.Bottom - h;
            Rectangle desired = new Rectangle(Math.Max(area.Left, Math.Min(area.Right - w, x)),
                Math.Max(area.Top, Math.Min(area.Bottom - h, y)), w, h);
            if (form.Bounds == desired && form.Region != null) return;
            form.Bounds = desired;
            int d = 2 * Scale(radius);
            using (var path = new GraphicsPath())
            {
                path.AddArc(0, 0, d, d, 180, 90);
                path.AddArc(w - d, 0, d, d, 270, 90);
                path.AddArc(w - d, h - d, d, d, 0, 90);
                path.AddArc(0, h - d, d, d, 90, 90);
                path.CloseFigure();
                form.Region = new Region(path);
            }
        }

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            if (!closing && e.CloseReason == CloseReason.UserClosing && !test && !exitRequested)
            {
                e.Cancel = true;
                Hide();
                return;
            }
            closing = true;
            timer.Dispose();
            if (registered) UnregisterHotKey(Handle, 1);
            model.Dispose();
            balloon?.Dispose();
            focus?.Dispose();
            base.OnFormClosing(e);
        }

        private bool exitRequested;
        private void Shutdown()
        {
            exitRequested = true;
            base.Close();
        }
    }

    // WinForms reminder stays visible even if Windows notification delivery is muted.
    internal sealed class ReminderBalloon : Form
    {
        private readonly Label label = new Label
        {
            Dock = DockStyle.Fill, AutoEllipsis = true, TextAlign = ContentAlignment.MiddleLeft,
            UseMnemonic = false, Padding = new Padding(16, 6, 16, 6), Cursor = Cursors.Hand
        };
        private Action clicked;
        protected override bool ShowWithoutActivation => true;
        internal ReminderBalloon()
        {
            FormBorderStyle = FormBorderStyle.None;
            ShowInTaskbar = false;
            StartPosition = FormStartPosition.Manual;
            TopMost = true;
            BackColor = Color.AliceBlue;
            ForeColor = Color.FromArgb(39, 62, 87);
            Font = new Font("Microsoft YaHei UI", 10);
            label.Click += (s, e) => clicked?.Invoke();
            Controls.Add(label);
        }
        internal void Progress(string text, Action action)
        {
            clicked = action;
            label.TextAlign = ContentAlignment.MiddleCenter;
            label.Text = text;
            if (!Visible) Show();
        }
        internal void Display(string title, string text, Action action)
        {
            clicked = action;
            label.Text = (title ?? "旺仔提醒") + "\r\n" + text + "\r\n点击查看提醒  ›";
            if (!Visible) Show();
        }
        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            if (e.CloseReason == CloseReason.UserClosing) { e.Cancel = true; Hide(); return; }
            base.OnFormClosing(e);
        }
    }
}

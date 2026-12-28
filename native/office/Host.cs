using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Linq;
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
    internal sealed partial class OfficeWindow : Form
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
        [DllImport("user32.dll")] private static extern IntPtr GetForegroundWindow();
        [DllImport("wtsapi32.dll")] private static extern bool WTSRegisterSessionNotification(IntPtr hwnd, int flags);
        [DllImport("wtsapi32.dll")] private static extern bool WTSUnRegisterSessionNotification(IntPtr hwnd);
        [DllImport("shell32.dll")] private static extern int SHQueryUserNotificationState(out int state);
        [DllImport("user32.dll")] private static extern bool GetLastInputInfo(ref LastInput info);
        [StructLayout(LayoutKind.Sequential)] private struct LastInput { public uint Size; public uint Time; }
        [StructLayout(LayoutKind.Sequential)] private struct MonitorInfo { public int Size; public Rect Monitor, Work; public uint Flags; }
        [DllImport("user32.dll")] private static extern IntPtr MonitorFromWindow(IntPtr hwnd, int flags);
        [DllImport("user32.dll")] private static extern bool GetMonitorInfo(IntPtr monitor, ref MonitorInfo info);
        private const int WtsChange = 0x02B1, PowerBroadcast = 0x0218;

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
        private MemoryService memory;
        private CompanionCoordinator companion;
        private ReminderBalloon balloon, focus;
        private bool pinned;
        private string progress = "", pageId = "";
        private JObject pending, reminder, officeSnapshot;
        private uint parentPid;
        private int ticks, tickSeq, petBits = 0x40;
        private long lastSnapshotId;
        private bool started, registered, ready, closing, failed, locked, suspended;
        private DateTime petUtc, snapshotUtc, stableUtc, lastExpireUtc;
        private DateTime? lastInteractionUtc;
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
            testFolder = test ? Path.Combine(Path.GetTempPath(), "Wangzai-Test-" + Guid.NewGuid().ToString("N")) : null;
            model = new ModelBridge(Post, testFolder == null ? null : Path.Combine(testFolder, "test.dat"));
            memory = new MemoryService(Post, new MemoryStore(testFolder == null ? null : Path.Combine(testFolder, MemoryStore.FileName)),
                () => model.Version, model.Setting, model.Ask, OpenMemory, running => model.Revoke(running));
            model.Memory = memory;
            companion = new CompanionCoordinator(new CompanionStore(testFolder == null ? null : Path.Combine(testFolder, CompanionStore.FileName)),
                memory, () => memory.Available, CompanionInput, Motion, OpenTarget, form => Position(form, 330, 148, 17));
            memory.Invalidated += ids => {
                if (closing || !IsHandleCreated) return;
                try { BeginInvoke((Action)(() => { if (!closing) companion.Invalidate(ids); })); }
                catch (InvalidOperationException) { }
            };
            Deactivate += (s, e) => { if (!test && !closing && !pinned && Visible) Hide(); };
            VisibleChanged += (s, e) =>
            {
                if (closing || test) return;
                if (Visible) companion.Withdraw();
                else if (reminder != null) Remind(reminder);
                else UpdateFocus();
            };
        }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            try { if (!test) WTSRegisterSessionNotification(Handle, 0); }
            catch (EntryPointNotFoundException) { }
        }

        private bool OpenMemory(Guid item, Guid visit)
        {
            if (!ready || closing) return false;
            Open("followUp", item.ToString("D"), visit.ToString("D"));
            return true;
        }

        private void Motion(int code)
        {
            if (!test && code >= 1 && code <= 3) PostMessage(parent, ToPet, (IntPtr)code, Handle);
        }

        private void OpenTarget(string target)
        {
            lastInteractionUtc = DateTime.UtcNow;
            Open(target);
        }

        // Everything the scheduler may know about the desk. No task titles or chat content.
        private CompanionInput CompanionInput()
        {
            if (!ready || officeSnapshot == null || closing) return null;
            var snapshot = officeSnapshot;
            DateTime now = DateTime.UtcNow;
            string next = snapshot["nextAlertUtc"]?.Type == JTokenType.String ? (string)snapshot["nextAlertUtc"] : null;
            DateTime nextAlert = DateTime.MinValue;
            if (next != null) DateTime.TryParse(next, null, System.Globalization.DateTimeStyles.RoundtripKind, out nextAlert);
            return new CompanionInput {
                NowUtc = now, LocalNow = DateTime.Now, ReadyUtc = stableUtc, SnapshotUtc = snapshotUtc, PetUtc = petUtc,
                CompletedToday = companion.ProgressAllowed && snapshot["completedToday"]?.Type == JTokenType.Integer ? (int)snapshot["completedToday"] : 0,
                AlertCount = reminder != null ? 1 : snapshot["alertCount"]?.Type == JTokenType.Integer ? (int)snapshot["alertCount"] : 0,
                Focus = !string.IsNullOrEmpty(progress) ? "running" : snapshot["focus"]?.Type == JTokenType.String ? (string)snapshot["focus"] : "none",
                NextAlertUtc = nextAlert == DateTime.MinValue ? (DateTime?)null : nextAlert.ToUniversalTime(),
                ModelBusy = model.Busy || snapshot["modelBusy"]?.Type == JTokenType.Boolean && (bool)snapshot["modelBusy"],
                MoveReminder = snapshot["moveReminderEnabled"]?.Type == JTokenType.Boolean && (bool)snapshot["moveReminderEnabled"],
                PanelVisible = Visible, PetBits = petBits, Locked = locked, Suspended = suspended,
                Presentation = Presenting(), Fullscreen = ForegroundFullscreen(), MemoryEnabled = memory.Enabled,
                Idle = IdleAllowed() ? (TimeSpan?)IdleTime() : null, LastPetInteractionUtc = lastInteractionUtc,
                Due = memory.ListDue(now)
            };
        }

        private bool IdleAllowed()
        {
            return companion != null && companion.Enabled && companion.IdleAllowed;
        }

        private TimeSpan IdleTime()
        {
            var info = new LastInput { Size = (uint)Marshal.SizeOf<LastInput>() };
            if (!GetLastInputInfo(ref info)) return TimeSpan.Zero;
            return TimeSpan.FromMilliseconds(unchecked(Environment.TickCount - (int)info.Time));
        }

        private static bool Presenting()
        {
            int state;
            try { return SHQueryUserNotificationState(out state) == 0 && state >= 2 && state <= 4; }
            catch (EntryPointNotFoundException) { return false; }
        }

        private static bool ForegroundFullscreen()
        {
            IntPtr front = GetForegroundWindow();
            if (front == IntPtr.Zero) return false;
            var bounds = new Rect();
            if (!GetWindowRect(front, out bounds)) return false;
            var info = new MonitorInfo { Size = Marshal.SizeOf<MonitorInfo>() };
            return GetMonitorInfo(MonitorFromWindow(front, 2), ref info) &&
                bounds.Left <= info.Monitor.Left + 2 && bounds.Top <= info.Monitor.Top + 2 &&
                bounds.Right >= info.Monitor.Right - 2 && bounds.Bottom >= info.Monitor.Bottom - 2;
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
                if (++ticks > 50) Shutdown();
                return;
            }
            if (GetWindowThreadProcessId(parent, out uint pid) == 0 || pid != parentPid)
            {
                Shutdown();
                return;
            }
            // An absolute-time check also runs while Chromium throttles hidden pages.
            if (ready)
            {
                var tick = new JObject { ["type"] = "tick" };
                if (companion.Enabled) tick["seq"] = ++tickSeq;
                Post(tick);
                // New deliveries require the reply to this tick. Silence a lost WebView.
                if (officeSnapshot == null || (DateTime.UtcNow - snapshotUtc).TotalSeconds > CompanionEngine.SnapshotMaxSeconds)
                    companion.Withdraw();
                if ((DateTime.UtcNow - lastExpireUtc).TotalHours >= 24) { lastExpireUtc = DateTime.UtcNow; memory.Expire(); }
            }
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

        // Only failure reasons are recorded here; never page content, prompts or keys.
        internal static void Diagnose(string message)
        {
            try
            {
                string folder = Path.Combine(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Wangzai", "Office"), "Diagnostics");
                Directory.CreateDirectory(folder);
                if (File.Exists(Path.Combine(folder, "host.log")) && new FileInfo(Path.Combine(folder, "host.log")).Length > 65536) File.Delete(Path.Combine(folder, "host.log"));
                File.AppendAllText(Path.Combine(folder, "host.log"), DateTime.UtcNow.ToString("o") + " " + message.Split('\n')[0] + Environment.NewLine);
            }
            catch (Exception) { }
        }

        // Any unhandled failure in the hidden helper is recorded and ends the process
        // instead of blocking on an invisible dialog; the pet then reports it unavailable.
        internal static void Report(Exception ex)
        {
            Exception root = ex?.GetBaseException() ?? new Exception("unknown");
            Diagnose("host error: " + root.GetType().Name + ": " + root.Message + " @ " + (root.StackTrace ?? "").Split('\n').FirstOrDefault()?.Trim());
            Environment.Exit(1);
        }

        private void Fail(string message)
        {
            if (closing || failed) return;
            Diagnose("load failed: " + message);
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
                Diagnose("page ready");
                status.Visible = false;
                stableUtc = DateTime.UtcNow;
                officeSnapshot = null;
                lastSnapshotId = 0;
                companion.Withdraw();
                pageId = Guid.NewGuid().ToString("N");
                memory.Ready(pageId);
                Post(new JObject { ["type"] = "office.capabilities", ["v"] = 1, ["memory"] = 1, ["companion"] = 1, ["pageId"] = pageId });
                Post(new JObject { ["type"] = "companion.init", ["v"] = 1, ["settings"] = companion.Summary() });
                if (pending != null) { Post(pending); pending = null; }
                if (Visible) browser.Focus();
                if (test) BeginInvoke((Action)CheckPage);
                return;
            }
            if (!ready) return;
            if (type.StartsWith("memory.", StringComparison.Ordinal)) { memory.Handle(msg); return; }
            if (type.StartsWith("companion.", StringComparison.Ordinal)) { Companion(msg); return; }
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
                    if (!string.IsNullOrEmpty(progress) && string.IsNullOrWhiteSpace(time)) companion.WorkEnded();
                    progress = string.IsNullOrWhiteSpace(time) ? "" : (paused ? "已暂停  " : "专注  ") + time;
                    if (!string.IsNullOrEmpty(progress)) companion.Withdraw();
                    UpdateFocus();
                    break;
                case "notify":
                    reminder = msg;
                    companion.Withdraw();
                    if (!Visible && !test) Remind(msg);
                    break;
                case "notify.clear":
                    if (reminder != null) companion.WorkEnded();
                    reminder = null;
                    balloon?.Hide();
                    UpdateFocus();
                    break;
                default: model.Handle(msg); break;
            }
        }

        private void Companion(JObject msg)
        {
            string type = (string)msg["type"];
            if (type == "companion.snapshot")
            {
                long snapshotId = msg["snapshotId"]?.Type == JTokenType.Integer ? (long)msg["snapshotId"] : 0;
                if ((string)msg["pageId"] != pageId || snapshotId <= lastSnapshotId ||
                    msg["seq"]?.Type == JTokenType.Integer && (int)msg["seq"] != tickSeq) return;
                lastSnapshotId = snapshotId;
                var next = new JObject { ["focus"] = msg["focus"]?.Type == JTokenType.String ? (string)msg["focus"] : "none" };
                if (msg["alertCount"]?.Type == JTokenType.Integer) next["alertCount"] = (int)msg["alertCount"];
                if (companion.ProgressAllowed && msg["completedToday"]?.Type == JTokenType.Integer)
                    next["completedToday"] = (int)msg["completedToday"];
                foreach (string key in new[] { "modelBusy", "moveReminderEnabled" })
                    if (msg[key]?.Type == JTokenType.Boolean) next[key] = (bool)msg[key];
                if (msg["nextAlertUtc"]?.Type == JTokenType.String) next["nextAlertUtc"] = (string)msg["nextAlertUtc"];
                officeSnapshot = next;
                snapshotUtc = DateTime.UtcNow;
                if (msg["seq"]?.Type == JTokenType.Integer) companion.Tick();
                return;
            }
            JObject result;
            try
            {
                if (type == "companion.feedback")
                {
                    companion.Respond(msg["deliveryId"]?.ToString(), msg["action"]?.ToString());
                    return;
                }
                if (type == "companion.history") result = companion.History();
                else if (type == "companion.configure") result = companion.Configure(msg);
                else return;
                result = new JObject { ["type"] = "companion.result", ["requestId"] = msg["requestId"], ["ok"] = true, ["data"] = result };
            }
            catch (MemoryException e)
            {
                result = new JObject { ["type"] = "companion.result", ["requestId"] = msg["requestId"], ["ok"] = false,
                    ["error"] = new JObject { ["code"] = e.Code, ["text"] = e.Message } };
            }
            Post(result);
            if (type == "companion.configure")
            {
                if (!companion.ProgressAllowed) officeSnapshot?.Remove("completedToday");
                Post(new JObject { ["type"] = "companion.init", ["v"] = 1, ["settings"] = companion.Summary() });
            }
        }

        protected override void WndProc(ref Message m)
        {
            if (m.Msg == WtsChange && started && !closing)
            {
                int reason = (int)m.WParam.ToInt64();
                // WTS_SESSION_LOCK / LOGOFF / console and remote disconnect lock; UNLOCK / LOGON / connects resume.
                if (reason == 0x7 || reason == 0x6 || reason == 0x2 || reason == 0x4) { locked = true; companion.Withdraw(); }
                else if (reason == 0x8 || reason == 0x5 || reason == 0x1 || reason == 0x3) { locked = false; stableUtc = DateTime.UtcNow; officeSnapshot = null; }
                return;
            }
            if (m.Msg == PowerBroadcast && started && !closing)
            {
                int reason = (int)m.WParam.ToInt64();
                if (reason == 0x4) { suspended = true; companion.Withdraw(); }
                else if (reason == 0x12 || reason == 0x7) { suspended = false; stableUtc = DateTime.UtcNow; officeSnapshot = null; }
                return;
            }
            if (started && !closing && m.Msg == FromPet && (unchecked((int)m.WParam.ToInt64()) & 0x80) != 0)
            {
                petBits = unchecked((int)m.WParam.ToInt64()) & 0x7F;
                petUtc = DateTime.UtcNow;
                if ((petBits & 0x4F) != 1) companion.Withdraw();
                return;
            }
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

        private void Open(string page, JToken id = null, string visit = null)
        {
            balloon?.Hide();
            lastInteractionUtc = DateTime.UtcNow;
            if (companion != null) companion.Withdraw();
            if (!Visible)
            {
                Position(this, 474, 606, 23);
                Show();
            }
            Activate();
            pending = new JObject { ["type"] = "open", ["page"] = page, ["hotkey"] = registered };
            if (id != null) pending["id"] = id;
            if (visit != null) pending["visit"] = visit;
            if (ready) { Post(pending); pending = null; browser.Focus(); }
        }

        private void Remind(JObject msg)
        {
            companion.Withdraw();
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
            var desired = FitToMonitor(area, pet, dpi, width, height);
            int w = desired.Width, h = desired.Height;
            if (form.Bounds == desired && form.Region != null) return;
            form.Bounds = desired;
            int d = 2 * (int)Math.Round(radius * dpi / 96.0);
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

        private static Rectangle FitToMonitor(Rectangle area, Rect pet, uint dpi, int width, int height)
        {
            int Scale(int n) => (int)Math.Round(n * dpi / 96.0);
            int gap = Scale(10);
            int w = Math.Min(Scale(width), area.Width), h = Math.Min(Scale(height), area.Height);
            int x = pet.Left - w - gap;
            if (x < area.Left && pet.Right + w + gap <= area.Right) x = pet.Right + gap;
            int y = pet.Bottom - h;
            return new Rectangle(Math.Max(area.Left, Math.Min(area.Right - w, x)),
                Math.Max(area.Top, Math.Min(area.Bottom - h, y)), w, h);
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
            try { if (!test && IsHandleCreated) WTSUnRegisterSessionNotification(Handle); } catch (EntryPointNotFoundException) { }
            companion.Dispose();
            model.Dispose();
            memory.Dispose();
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

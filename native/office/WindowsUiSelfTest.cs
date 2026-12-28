using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace Wangzai.Office
{
    // Runs only for --ui-test. Use a disposable WebView profile and real CurrentUser
    // encryption for both temporary stores. No model or user profile is needed.
    internal sealed partial class OfficeWindow
    {
        private readonly string testFolder;
        private bool testReload;
        private string testStep;
        private const string Example = "Office-UI-sample-4736";

        private static void Require(bool valid, string step)
        {
            if (!valid) throw new InvalidOperationException(step);
        }

        private async Task WaitForPage(string step, string condition)
        {
            testStep = step;
            var elapsed = Stopwatch.StartNew();
            do
            {
                if (closing) throw new OperationCanceledException();
                if (await browser.ExecuteScriptAsync("Boolean(" + condition + ")") == "true") return;
                await Task.Delay(50);
            } while (elapsed.ElapsedMilliseconds < 5000);
            throw new TimeoutException(step);
        }

        private async Task RunPage(string step, string script)
        {
            testStep = step;
            string result = await browser.ExecuteScriptAsync("(() => {" + script + ";return true})()");
            Require(result == "true", step);
        }

        private Task ClickPage(string action)
        {
            return RunPage(action, "document.querySelector('[data-a=\"" + action + "\"]').click()");
        }

        private async Task OpenMemoryFromHome()
        {
            await WaitForPage("ready", "document.querySelector('#office textarea#quick') && window.chrome.webview && window.localStorage && mem.ready && comp.settings");
            await RunPage("local query", "const box=document.querySelector('#quick');box.value='旺仔记得什么？';" +
                "box.dispatchEvent(new Event('input',{bubbles:true}));document.querySelector('[data-a=quick]').click()");
            await WaitForPage("memory list", "page==='memory' && mem.loaded && !mem.loading");
        }

        private async void CheckPage()
        {
            if (!test || closing) return;
            try
            {
                Open("home");
                await OpenMemoryFromHome();
                string file = Path.Combine(testFolder, MemoryStore.FileName);
                if (!testReload)
                {
                    await WaitForPage("default off", "!mem.enabled && !comp.settings.enabled && !model.model");
                    await ClickPage("memEnable");
                    await WaitForPage("empty list", "mem.enabled && mem.loaded && !mem.loading && mem.total===0");
                    await ClickPage("memNew");
                    await RunPage("draft", "document.querySelector('#memKindSel').value='preference';" +
                        "document.querySelector('#memText').value='" + Example + "'");
                    await ClickPage("memChat");
                    await ClickPage("memSave");
                    await WaitForPage("saved", "page==='memory' && mem.loaded && mem.items.length===1 && mem.items[0].allowChat");
                    await RunPage("open saved item", "document.querySelector('.memcard button').click()");
                    await WaitForPage("draft round trip", "document.querySelector('#memText')?.value==='" + Example + "'");
                    await ClickPage("memPause");
                    await WaitForPage("paused", "page==='memory' && mem.loaded && mem.items[0]?.state==='paused'");
                    testStep = "encrypted store";
                    Require(!Encoding.UTF8.GetString(File.ReadAllBytes(file)).Contains(Example), "plaintext file");
                    var reopened = new MemoryStore(file);
                    Require(reopened.Read(s => s.Enabled && s.Items.Single().Text == Example && s.Items.Single().State == "paused"), "DPAPI reload");
                    memory.ExpireNow();
                    Console.WriteLine("PASS WebView2 save, pause and DPAPI store reopen");
                    testReload = true;
                    browser.CoreWebView2.Reload();
                    return; // A new ready handshake calls CheckPage again.
                }

                await WaitForPage("restore settings", "mem.enabled && mem.items[0]?.state==='paused'");
                await RunPage("open paused item", "document.querySelector('.memcard button').click()");
                await WaitForPage("restore button", "document.querySelector('[data-a=memPause]')");
                await ClickPage("memPause");
                await WaitForPage("resumed", "page==='memory' && mem.loaded && mem.items[0]?.state==='active'");
                await ClickPage("memToggle");
                await WaitForPage("read while off", "!mem.enabled && mem.loaded && document.querySelector('.memcard button')");
                await RunPage("open while off", "document.querySelector('.memcard button').click()");
                await WaitForPage("delete while off", "document.querySelector('[data-a=memDelete]') && !document.querySelector('[data-a=memSave]')");
                await ClickPage("memDelete");
                await ClickPage("memDelete");
                await WaitForPage("deleted", "page==='memory' && mem.loaded && mem.total===0 && !JSON.stringify(localStorage).includes('" + Example + "')");
                Require(new MemoryStore(file).Read(s => !s.Enabled && s.Items.Count == 0), "delete persisted");
                Console.WriteLine("PASS WebView2 reload, resume, disabled local delete and storage isolation");

                await ClickPage("settings");
                await ClickPage("companion");
                await WaitForPage("companion settings", "page==='companion' && Array.isArray(viewdata.history)");
                await ClickPage("compToggle");
                await WaitForPage("companion on", "comp.settings.enabled && !comp.settings.progress");
                await ClickPage("compProgress");
                await WaitForPage("progress opt-in", "comp.settings.progress");
                await ClickPage("compProgress");
                await WaitForPage("progress opt-out", "!comp.settings.progress");
                await ClickPage("compToggle");
                await WaitForPage("companion off", "!comp.settings.enabled");
                var settings = new CompanionStore(Path.Combine(testFolder, CompanionStore.FileName));
                Require(settings.Present && !settings.Unreadable && !settings.Current.Settings.Enabled && !settings.Current.Settings.Progress, "companion persisted");
                Console.WriteLine("PASS WebView2 companion settings and progress consent persisted");

                testStep = "window messages";
                for (int bits = 0; bits < 128; bits++)
                {
                    SendMessage(Handle, FromPet, (IntPtr)(0x80 | bits), IntPtr.Zero);
                    Require(petBits == bits, "desk state");
                }
                SendMessage(Handle, WtsChange, (IntPtr)7, IntPtr.Zero);
                Require(locked, "session lock");
                SendMessage(Handle, WtsChange, (IntPtr)8, IntPtr.Zero);
                Require(!locked && officeSnapshot == null, "session unlock");
                SendMessage(Handle, PowerBroadcast, (IntPtr)4, IntPtr.Zero);
                Require(suspended, "suspend");
                SendMessage(Handle, PowerBroadcast, (IntPtr)18, IntPtr.Zero);
                Require(!suspended && officeSnapshot == null, "resume");
                Console.WriteLine("PASS Win32 window message handling: 128 status flags, simulated lock/unlock and suspend/resume");

                testStep = "balloon";
                await CheckCompanionBalloon();
                Hide();
                CheckPreemption();
                ExitCode = 0;
            }
            catch (Exception ex)
            {
                Console.Error.WriteLine("FAIL Office UI " + testStep + " (" + ex.GetType().Name + ")");
                if (ex is InvalidOperationException || ex is TimeoutException) Console.Error.WriteLine(ex.Message);
            }
            if (!closing) Shutdown();
        }

        // Use the real coordinator, window message handlers and store, but advance
        // an isolated morning clock instead of depending on the runner's time zone.
        private void CheckPreemption()
        {
            var original = companion;
            try
            {
                foreach (string reason in new[] { "capture", "lock", "suspend", "reminder" })
                {
                    testStep = "preemption " + reason;
                    var store = new CompanionStore(Path.Combine(testFolder, reason + ".dat"));
                    store.Transact(s => { s.Settings.Enabled = true; return true; });
                    var morning = DateTime.Today.AddHours(9);
                    var input = new CompanionInput {
                        LocalNow = morning, NowUtc = morning.ToUniversalTime(),
                        ReadyUtc = morning.ToUniversalTime().AddMinutes(-2), PetBits = 1,
                        LastPetInteractionUtc = morning.ToUniversalTime().AddSeconds(-10)
                    };
                    Form notice = null;
                    using (var scheduler = new CompanionCoordinator(store, memory, () => memory.Available,
                        () => input, Motion, OpenTarget, form => { notice = form; Position(form, 330, 148, 17); }))
                    {
                        companion = scheduler;
                        input.SnapshotUtc = input.PetUtc = input.NowUtc;
                        companion.Tick();
                        Require(notice == null, "early greeting");
                        input.LocalNow = morning.AddSeconds(61);
                        input.SnapshotUtc = input.PetUtc = input.NowUtc = input.LocalNow.ToUniversalTime();
                        companion.Tick();
                        Require(notice?.Visible == true && store.Current.Deliveries.Single().State == "shown", "missing greeting");
                        switch (reason)
                        {
                            case "capture": SendMessage(Handle, FromPet, (IntPtr)0x89, IntPtr.Zero); break;
                            case "lock": SendMessage(Handle, WtsChange, (IntPtr)7, IntPtr.Zero); break;
                            case "suspend": SendMessage(Handle, PowerBroadcast, (IntPtr)4, IntPtr.Zero); break;
                            case "reminder":
                                Remind(new Newtonsoft.Json.Linq.JObject { ["title"] = "Office", ["text"] = "Reminder" });
                                Require(balloon.Visible, "reminder missing");
                                balloon.Hide();
                                break;
                        }
                        Require(!notice.Visible && store.Current.Deliveries.Single().State == "preempted", "notice was not withdrawn");
                        if (locked) SendMessage(Handle, WtsChange, (IntPtr)8, IntPtr.Zero);
                        if (suspended) SendMessage(Handle, PowerBroadcast, (IntPtr)18, IntPtr.Zero);
                        SendMessage(Handle, FromPet, (IntPtr)0x81, IntPtr.Zero);
                        companion.Tick();
                        Require(!notice.Visible && store.Current.DayCount == 1 && store.Current.Deliveries.Count == 1, "notice replayed");
                    }
                }
            }
            finally { companion = original; }
            Console.WriteLine("PASS real companion greeting preempted by capture, lock, suspend and Office reminder without replay");
        }

        [DllImport("user32.dll", EntryPoint = "GetWindowLongW")]
        private static extern int GetWindowLong(IntPtr hwnd, int index);

        private static void CheckFocus(CompanionBalloon popup, IntPtr before)
        {
            Require(popup.Visible, "balloon failed to appear");
            const int GWL_EXSTYLE = -20, WS_EX_TOPMOST = 8;
            Require((GetWindowLong(popup.Handle, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0, "balloon lost topmost");
            var after = GetForegroundWindow();
            Require(after != popup.Handle, "balloon took foreground");
            Require(!popup.ContainsFocus, "balloon took keyboard focus");
            Require(after == before, "foreground changed during display");
        }

        private async Task CheckCompanionBalloon()
        {
            using (var popup = new CompanionBalloon())
            {
                int activations = 0;
                popup.Activated += (s, e) => activations++;
                var area = new Rectangle(-1920, -120, 1920, 1080);
                foreach (uint dpi in new uint[] { 96, 120, 144 })
                {
                    foreach (var corner in new[] { area.Location, new Point(area.Right, area.Bottom) })
                    {
                        var pet = new Rect { Left = corner.X, Right = corner.X, Top = corner.Y, Bottom = corner.Y };
                        var desired = FitToMonitor(area, pet, dpi, 330, 148);
                        Require(area.Contains(desired), "negative work area");
                        popup.Size = desired.Size;
                    }
                    popup.Location = Screen.FromHandle(Handle).WorkingArea.Location;
                    string outcome = null;
                    testStep = "balloon " + dpi + " DPI";
                    IntPtr foreground = GetForegroundWindow();
                    popup.Display("Test", "Local sample", true, value => outcome = value, () => outcome = "timeout");
                    CheckFocus(popup, foreground);
                    await Task.Delay(100);
                    CheckFocus(popup, foreground);
                    var layout = (TableLayoutPanel)popup.Controls[0];
                    var row = (TableLayoutPanel)layout.GetControlFromPosition(0, 2);
                    var buttons = row.Controls.OfType<Button>().ToArray();
                    Require(buttons.Length == 4 && buttons.All(b => b.Visible && b.Enabled && b.CanSelect && b.Width > 0 && b.Height > 0 &&
                        row.ClientRectangle.Contains(b.Bounds)), "clipped buttons");
                    buttons.Single(b => b.Text == "稍后").PerformClick();
                    Require(outcome == "snooze" && !popup.Visible, "snooze button");
                    testStep += " repeat";
                    popup.Display("Test", "Local sample", false, value => outcome = value, () => outcome = "timeout");
                    CheckFocus(popup, foreground);
                    Require(buttons.Count(b => b.Visible) == 3, "duplicate snooze control");
                    buttons.Single(b => b.Text == "看看").PerformClick();
                    Require(outcome == "opened" && !popup.Visible, "open button");
                    foreach (string action in new[] { "muted", "closed" })
                    {
                        popup.Display("Test", "Local sample", true, value => outcome = value, () => outcome = "timeout");
                        CheckFocus(popup, foreground);
                        buttons.Single(b => b.Text == (action == "muted" ? "今天安静" : "×")).PerformClick();
                        Require(outcome == action && !popup.Visible, action + " button");
                    }
                    Require(activations == 0, "balloon activated briefly");
                }

                testStep = "balloon timeout";
                int timeouts = 0;
                popup.Display("Test", "Local sample", true, null, () => timeouts++);
                var outside = popup.PointToScreen(new Point(-2, -2));
                var inside = popup.PointToScreen(new Point(10, 10));
                for (int i = 0; i < 11; i++) popup.AdvanceSecond(outside);
                for (int i = 0; i < 15; i++) popup.AdvanceSecond(inside);
                Require(popup.Visible && timeouts == 0, "hover did not pause timeout");
                popup.AdvanceSecond(outside);
                Require(!popup.Visible && timeouts == 1, "timeout after leaving");

                testStep = "balloon keyboard access";
                popup.Display("Test", "Local sample", true, null, () => timeouts++);
                var look = popup.Controls[0].Controls.OfType<TableLayoutPanel>().Single().Controls.OfType<Button>().Single(b => b.Text == "看看");
                Require(look.Focus() && popup.ContainsFocus, "explicit keyboard focus");
                for (int i = 0; i < 59; i++) popup.AdvanceSecond(outside);
                Require(popup.Visible && timeouts == 1, "keyboard focus did not pause timeout");
                popup.AdvanceSecond(outside);
                Require(!popup.Visible && timeouts == 2, "60 second cap");
            }
            Console.WriteLine("PASS non-activating WinForms balloon, buttons and simulated 96/120/144 DPI negative work areas");
            Console.WriteLine("PASS balloon keyboard focus, simulated pointer hover and 12/60 second countdown");
        }
    }
}

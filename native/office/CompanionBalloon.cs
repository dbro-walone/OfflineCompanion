using System;
using System.Drawing;
using System.Windows.Forms;

namespace Wangzai.Office
{
    // Non-activating notice. It never takes the foreground, plays no sound and
    // changes neither the cursor nor the user's input target.
    internal sealed class CompanionBalloon : Form
    {
        private readonly Label title = new Label { AutoEllipsis = true, UseMnemonic = false, Font = new Font("Microsoft YaHei UI", 10f, FontStyle.Bold) };
        private readonly Label body = new Label { AutoEllipsis = false, UseMnemonic = false, Font = new Font("Microsoft YaHei UI", 10f) };
        private readonly Button look = new Button(), later = new Button(), mute = new Button(), close = new Button();
        private readonly Timer timer = new Timer { Interval = 1000 };
        private Action<string> feedback;
        private Action timeout;
        private int elapsed, total;

        protected override bool ShowWithoutActivation { get { return true; } }

        // Form.TopMost makes WinForms explicitly focus a child during Show().
        // Request the same z-order directly on the HWND without activating it.
        protected override CreateParams CreateParams
        {
            get
            {
                const int WS_EX_NOACTIVATE = 0x08000000, WS_EX_TOPMOST = 0x00000008;
                var parameters = base.CreateParams;
                parameters.ExStyle |= WS_EX_NOACTIVATE | WS_EX_TOPMOST;
                return parameters;
            }
        }

        internal CompanionBalloon()
        {
            FormBorderStyle = FormBorderStyle.None;
            ShowInTaskbar = false;
            StartPosition = FormStartPosition.Manual;
            AutoScaleMode = AutoScaleMode.None;
            BackColor = Color.AliceBlue;
            ForeColor = Color.FromArgb(39, 62, 87);
            var pad = new Padding(14);
            var layout = new TableLayoutPanel { Dock = DockStyle.Fill, Padding = pad, ColumnCount = 1, RowCount = 3 };
            layout.RowStyles.Add(new RowStyle(SizeType.Percent, 25));
            layout.RowStyles.Add(new RowStyle(SizeType.Percent, 40));
            layout.RowStyles.Add(new RowStyle(SizeType.Percent, 35));
            title.Dock = DockStyle.Fill; body.Dock = DockStyle.Fill;
            var row = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 4, RowCount = 1, Margin = Padding.Empty };
            foreach (int width in new[] { 25, 25, 33, 17 }) row.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, width));
            foreach (var b in new[] { look, later, mute, close }) row.Controls.Add(b);
            layout.Controls.Add(title, 0, 0); layout.Controls.Add(body, 0, 1); layout.Controls.Add(row, 0, 2);
            Controls.Add(layout);
            foreach (var b in new[] { look, later, mute, close })
            {
                b.FlatStyle = FlatStyle.Flat; b.FlatAppearance.BorderColor = Color.FromArgb(0xB7, 0xCD, 0xE8); b.BackColor = Color.White; b.ForeColor = Color.FromArgb(39, 62, 87);
                b.Font = new Font("Microsoft YaHei UI", 9f); b.Dock = DockStyle.Fill; b.Cursor = Cursors.Hand; b.Margin = new Padding(2, 3, 2, 1);
            }
            look.Text = "看看"; later.Text = "稍后"; mute.Text = "今天安静"; close.Text = "×";
            close.AccessibleName = "关闭";
            title.Cursor = body.Cursor = Cursors.Hand;
            title.Click += (s, e) => Act("opened");
            body.Click += (s, e) => Act("opened");
            look.Click += (s, e) => Act("opened");
            later.Click += (s, e) => Act("snooze");
            mute.Click += (s, e) => Act("muted");
            close.Click += (s, e) => Act("closed");
            timer.Tick += (s, e) => AdvanceSecond(Cursor.Position);
        }

        internal void AdvanceSecond(Point cursor)
        {
            if (!Visible) return;
            bool interacting = ContainsFocus || ClientRectangle.Contains(PointToClient(cursor));
            if (++total < 60 && (interacting || ++elapsed < 12)) return;
            var done = timeout;
            Hide();
            done?.Invoke();
        }

        private void Act(string action)
        {
            var call = feedback;
            if (action != "nothing") Hide();
            call?.Invoke(action);
        }

        internal void Display(string heading, string text, bool canSnooze, Action<string> onAction, Action onTimeout)
        {
            feedback = onAction; timeout = onTimeout; elapsed = total = 0;
            title.Text = heading; body.Text = text;
            later.Visible = canSnooze;
            var columns = ((TableLayoutPanel)look.Parent).ColumnStyles;
            columns[1].Width = canSnooze ? 25 : 0;
            columns[0].Width = canSnooze ? 25 : 50;
            if (!Visible) Show();
            timer.Start();
        }

        internal new void Hide() { timer.Stop(); base.Hide(); }

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            if (e.CloseReason == CloseReason.UserClosing) { e.Cancel = true; Act("closed"); return; }
            timer.Dispose();
            base.OnFormClosing(e);
        }
    }
}

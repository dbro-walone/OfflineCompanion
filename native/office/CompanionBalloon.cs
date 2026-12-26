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
        private readonly Label body = new Label { AutoEllipsis = false, UseMnemonic = false, MaximumSize = new Size(236, 0), Font = new Font("Microsoft YaHei UI", 10f) };
        private readonly Button look = new Button(), later = new Button(), mute = new Button(), close = new Button();
        private readonly Timer timer = new Timer { Interval = 1000 };
        private Action<string> feedback;
        private Action timeout;
        private int elapsed, total;
        private bool hover;

        protected override bool ShowWithoutActivation { get { return true; } }

        internal CompanionBalloon()
        {
            FormBorderStyle = FormBorderStyle.None;
            ShowInTaskbar = false;
            StartPosition = FormStartPosition.Manual;
            TopMost = true;
            AutoScaleMode = AutoScaleMode.None;
            BackColor = Color.AliceBlue;
            ForeColor = Color.FromArgb(39, 62, 87);
            var pad = new Padding(14);
            var layout = new TableLayoutPanel { Dock = DockStyle.Fill, Padding = pad, ColumnCount = 1, RowCount = 3 };
            title.Dock = DockStyle.Fill; body.Dock = DockStyle.Fill;
            var row = new TableLayoutPanel { Dock = DockStyle.Fill, AutoSize = true, ColumnCount = 4 };
            foreach (var b in new[] { look, later, mute, close }) row.Controls.Add(b);
            layout.Controls.Add(title, 0, 0); layout.Controls.Add(body, 0, 1); layout.Controls.Add(row, 0, 2);
            Controls.Add(layout);
            foreach (var b in new[] { look, later, mute, close })
            {
                b.FlatStyle = FlatStyle.Flat; b.FlatAppearance.BorderColor = Color.FromArgb(0xB7, 0xCD, 0xE8); b.BackColor = Color.White; b.ForeColor = Color.FromArgb(39, 62, 87);
                b.Font = new Font("Microsoft YaHei UI", 9f); b.Height = 28; b.Cursor = Cursors.Hand; b.Margin = new Padding(0, 9, 6, 0); b.MinimumSize = new Size(58, 28);
            }
            look.Text = "看看"; later.Text = "稍后"; mute.Text = "今天安静"; close.Text = "×";
            look.DialogResult = DialogResult.OK;
            look.Click += (s, e) => Act("opened");
            later.Click += (s, e) => Act("snooze");
            mute.Click += (s, e) => Act("muted");
            close.Click += (s, e) => Act("closed");
            title.MouseEnter += (s, e) => hover = true; body.MouseEnter += (s, e) => hover = true;
            title.MouseLeave += (s, e) => hover = false; body.MouseLeave += (s, e) => hover = false;
            timer.Tick += (s, e) => {
                if (++total >= 60 || !hover && ++elapsed >= 12) { timer.Stop(); var done = timeout; Hide(); done?.Invoke(); }
            };
        }

        private void Act(string action)
        {
            var call = feedback;
            if (action != "nothing") Hide();
            call?.Invoke(action);
        }

        internal void Display(string heading, string text, bool canSnooze, Action<string> onAction, Action onTimeout)
        {
            feedback = onAction; timeout = onTimeout; elapsed = total = 0; hover = false;
            title.Text = heading; body.Text = text;
            later.Visible = canSnooze;
            if (!Visible) Show();
            timer.Start();
        }

        internal new void Hide() { timer.Stop(); base.Hide(); }

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            if (e.CloseReason == CloseReason.UserClosing) { e.Cancel = true; Hide(); return; }
            timer.Dispose();
            base.OnFormClosing(e);
        }
    }
}

using System;
using System.Collections.Generic;
using System.Linq;
using System.Windows.Forms;
using Newtonsoft.Json.Linq;

namespace Wangzai.Office
{
    // Glue between the pure rules, the persisted budget, the office page and the
    // desktop balloon. All members run on the window thread.
    internal sealed class CompanionCoordinator : IDisposable
    {
        private readonly CompanionStore store;
        private readonly CompanionEngine engine = new CompanionEngine();
        private readonly IFollowUpSource followUps;
        private readonly Func<CompanionInput> input;
        private readonly Action<int> motion;
        private readonly Action<string> open;
        private readonly Action<Form> place;
        private CompanionBalloon balloon;
        private Candidate showing;

        public CompanionCoordinator(CompanionStore store, IFollowUpSource followUps, Func<bool> memoryAvailable,
            Func<CompanionInput> input, Action<int> motion, Action<string> open, Action<Form> place)
        {
            this.store = store; this.followUps = followUps; this.input = input; this.motion = motion; this.open = open; this.place = place;
            engine.MemoryAvailable = memoryAvailable();
        }

        public bool Enabled { get { return !store.Unreadable && store.Current.Settings.Enabled; } }
        public bool IdleAllowed { get { return Enabled && store.Current.Settings.IdleAllowed; } }
        public string LastReason { get; private set; }

        public JObject Summary()
        {
            var state = store.Current;
            JObject summary = engine.Summary(state);
            summary["available"] = !store.Unreadable;
            summary["revision"] = state.Revision;
            return summary;
        }

        public JObject History()
        {
            DateTime now = DateTime.UtcNow;
            var rows = store.Current.Deliveries.Where(d => d.State != "reserved" && (now - d.AtUtc).TotalDays < 7)
                .OrderByDescending(d => d.AtUtc).Take(50)
                .Select(d => new JObject { ["atUtc"] = d.AtUtc, ["rule"] = d.Rule, ["state"] = d.State });
            return new JObject { ["items"] = new JArray(rows) };
        }

        public JObject Configure(JObject request)
        {
            if (request["reset"]?.Type == JTokenType.Boolean && (bool)request["reset"])
            {
                Withdraw();
                store.Reset();
                return Summary();
            }
            if (store.Unreadable) throw new MemoryException("unavailable", "陪伴记录暂时无法读取，请在设置中确认后重置。");
            if (request["patch"] != null && request["patch"].Type == JTokenType.Object)
            {
                var next = CompanionEngine.Validate((JObject)request["patch"], store.Current.Settings, engine.MemoryAvailable);
                store.Transact(state => {
                    bool was = state.Settings.Enabled;
                    state.Settings = next;
                    if (was && !next.Enabled) engine.Cancel(state, DateTime.UtcNow);
                    return true;
                });
                if (!next.Enabled) Withdraw();
            }
            string pause = request["pause"]?.ToString();
            if (pause != null)
            {
                store.Transact(state => {
                    switch (pause)
                    {
                        case "hour": state.PausedUntilUtc = DateTime.UtcNow.AddHours(1); state.PausedManual = false; break;
                        case "today": state.PausedManual = false; state.MutedUntilUtc = DateTime.Now.Date.AddDays(1).ToUniversalTime(); break;
                        case "manual": state.PausedManual = true; break;
                        default: state.PausedUntilUtc = null; state.PausedManual = false; break;
                    }
                    return true;
                });
                Withdraw();
            }
            if (request["unmute"]?.Type == JTokenType.Boolean && (bool)request["unmute"])
                store.Transact(state => { state.MutedUntilUtc = null; return true; });
            if (request["clearHistory"]?.Type == JTokenType.Boolean && (bool)request["clearHistory"])
                store.Transact(state => {
                    // Keep only what deduplication and the rolling budget still need.
                    state.Deliveries.Clear();
                    return true;
                });
            if (request["resumeRule"]?.Type == JTokenType.String)
            {
                string rule = (string)request["resumeRule"];
                store.Transact(state => { RuleStat stat; if (state.Stats.TryGetValue(rule, out stat)) stat.PausedUntilUtc = null; return true; });
            }
            return Summary();
        }

        // Immediate preemption by work, reminders or the environment.
        private static bool Blocked(CompanionInput i)
        {
            return i.Locked || i.Suspended || i.Presentation || i.PanelVisible || i.ModelBusy || i.AlertCount > 0 || i.Focus != "none" ||
                i.Fullscreen || (i.PetBits & 0x40) != 0 || (i.PetBits & 0x01) == 0;
        }

        public void Tick()
        {
            if (store.Unreadable || !store.Current.Settings.Enabled) { Withdraw(); return; }
            CompanionInput now = input();
            if (now == null) return;
            if (showing != null)
            {
                if (Blocked(now) || now.NowUtc >= showing.ExpiresUtc || !Eligible(showing, now)) Withdraw();
                if (showing != null) return;
            }
            var state = store.Current;
            engine.Sample(state, now);
            Decision decision = engine.Evaluate(state, now);
            LastReason = decision.Reason;
            Candidate c = decision.Candidate;
            if (c == null || !Eligible(c, now)) return;
            try { store.Transact(s => { engine.Reserved(s, c, now.NowUtc); return true; }); }
            catch (MemoryException) { return; }
            CompanionInput again = input();
            if (again == null || Blocked(again) || again.NowUtc >= c.ExpiresUtc || !Eligible(c, again))
            {
                try { store.Transact(s => { engine.Withdraw(s, c.DeliveryId); return true; }); } catch (MemoryException) { }
                return;
            }
            showing = c;
            try
            {
                if (balloon == null) balloon = new CompanionBalloon();
                bool snooze = c.CanSnooze && !c.Resumed && (c.ExpiresUtc - now.NowUtc).TotalMinutes > 15 && !(state.MutedUntilUtc > now.NowUtc) && state.Pending == null;
                balloon.Display(CompanionEngine.Title(c.Rule), CompanionEngine.Text(c.Rule), snooze, Feedback, () => Feedback("timeout"));
                place(balloon);
                store.Transact(s => { engine.Shown(s, c.DeliveryId, now.NowUtc, now.LocalNow); return true; });
            }
            catch (Exception) { showing = null; try { store.Transact(s => { engine.Withdraw(s, c.DeliveryId); return true; }); } catch (MemoryException) { } return; }
            if (state.Settings.Motions && (now.PetBits & 0x30) == 0 && (now.PetBits & 0x01) != 0) motion(c.Motion);
        }

        private bool Eligible(Candidate c, CompanionInput now)
        {
            return c.FollowUpId == null || followUps.IsEligible(c.FollowUpId.Value, c.ItemVersion, now.NowUtc);
        }

        public void Withdraw()
        {
            if (showing == null) return;
            string id = showing.DeliveryId;
            showing = null;
            balloon?.Hide();
            try { store.Transact(s => { engine.Withdraw(s, id); return true; }); } catch (MemoryException) { }
        }

        private void Feedback(string action)
        {
            Candidate c = showing;
            if (c == null) return;
            Apply(c, action);
        }

        // Page and native buttons share this path. Only the delivery currently on screen accepts feedback.
        public void Respond(string deliveryId, string action)
        {
            if (showing == null || showing.DeliveryId != deliveryId || !(action == "opened" || action == "snooze" || action == "muted" || action == "closed")) return;
            Candidate c = showing;
            balloon?.Hide();
            Apply(c, action);
        }

        private void Apply(Candidate c, string action)
        {
            showing = null;
            string outcome = null;
            try { outcome = store.Transact(s => engine.Feedback(s, c.DeliveryId, action, DateTime.UtcNow, DateTime.Now)); }
            catch (MemoryException) { }
            if (c.FollowUpId != null && outcome != null) followUps.Finish(c.FollowUpId.Value, outcome);
            if (action == "opened")
            {
                if (c.FollowUpId != null)
                {
                    if (followUps.OpenDetail(c.FollowUpId.Value, c.ItemVersion)) return;
                    followUps.Finish(c.FollowUpId.Value, "dismissed");
                }
                open(c.Target);
            }
        }

        public void Dispose()
        {
            Withdraw();
            balloon?.Dispose();
            balloon = null;
        }
    }
}

using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using Newtonsoft.Json;
using Newtonsoft.Json.Linq;

namespace Wangzai.Office
{
    internal sealed class CompanionSettings
    {
        public bool Enabled, QuietEnabled = true, Greeting = true, Motions = true, IdleAllowed;
        public bool Returning, Break, Progress, FollowUp;
        public string Frequency = "medium";
        public int QuietStart = 22 * 60, QuietEnd = 8 * 60, BreakMinutes = 60, WrapUpMinute = 18 * 60;
        public static readonly string[] Frequencies = { "quiet", "medium", "active" };
        public static readonly int[] BreakChoices = { 45, 60, 90 };
        public int DailyCap { get { return Frequency == "quiet" ? 1 : Frequency == "active" ? 5 : 3; } }
        public int CooldownMinutes { get { return Frequency == "quiet" ? 240 : Frequency == "active" ? 60 : 120; } }
        public CompanionSettings Copy() { return Json.Clone(this); }
    }

    internal sealed class RuleStat
    {
        public int IgnoredStreak;
        public DateTime? PausedUntilUtc;
    }

    internal sealed class Delivery
    {
        public string Id, Rule, Key, State, Feedback, Target;
        public DateTime AtUtc, ExpiresUtc, DueUtc;
        public Guid? FollowUpId;
        public int ItemVersion;
        public bool Resumed;
    }

    internal sealed class CompanionState
    {
        public int SchemaVersion = 1;
        public long Revision;
        public CompanionSettings Settings = new CompanionSettings();
        public DateTime? MutedUntilUtc, PausedUntilUtc, LastShownUtc, QuietAfterUtc;
        public bool PausedManual;
        public string Day = "";
        public int DayCount;
        public List<DateTime> Recent = new List<DateTime>();
        public Dictionary<string, DateTime> UsedKeys = new Dictionary<string, DateTime>();
        public Dictionary<string, RuleStat> Stats = new Dictionary<string, RuleStat>();
        public List<Delivery> Deliveries = new List<Delivery>();
        public Delivery Pending;
    }

    internal sealed class CompanionInput
    {
        public DateTime NowUtc, LocalNow, ReadyUtc, SnapshotUtc, PetUtc;
        public int CompletedToday, AlertCount;
        public string Focus = "none";
        public DateTime? NextAlertUtc;
        public bool ModelBusy, MoveReminder, PanelVisible;
        public int PetBits;
        public bool Locked, Fullscreen, Presentation, Suspended, MemoryEnabled;
        public TimeSpan? Idle;
        public DateTime? LastPetInteractionUtc;
        public IList<FollowUp> Due = new FollowUp[0];
    }

    internal sealed class Candidate
    {
        public string Rule, Key, Target, Title, Text;
        public DateTime ExpiresUtc;
        public Guid? FollowUpId;
        public int ItemVersion;
        public int Motion;
        public bool Resumed;
        public bool CanSnooze;
        public string DeliveryId = Guid.NewGuid().ToString("N");
    }

    internal sealed class Decision
    {
        public readonly Candidate Candidate;
        public readonly string Reason;
        public Decision(Candidate candidate, string reason) { Candidate = candidate; Reason = reason; }
    }

    // Pure scheduling rules. Time, state and the memory source are supplied by the caller,
    // so every acceptance case can be replayed with a fake clock.
    internal sealed class CompanionEngine
    {
        public sealed class Session
        {
            public double UseSeconds;
            public DateTime LastSampleUtc;
            public bool Sampling;
            public string Segment = "";
            public int BaselineCompleted = -1;
            public DateTime? ReturnAtUtc, MilestoneAtUtc;
            public bool Away;
            public DateTime? PresentSinceUtc;
            public DateTime? LastInteractionUtc;
        }

        public readonly Session Live = new Session();
        public const int SnapshotMaxSeconds = 3, MotionWave = 1, MotionDrink = 2, MotionSmile = 3;
        private const int MaxHistory = 50;
        private static readonly TimeSpan HistoryAge = TimeSpan.FromDays(7);
        public bool MemoryAvailable;

        public static int Minutes(string text)
        {
            DateTime parsed;
            return DateTime.TryParseExact(text ?? "", "H:mm", CultureInfo.InvariantCulture, DateTimeStyles.None, out parsed) ? parsed.Hour * 60 + parsed.Minute : -1;
        }

        public static string Clock(int minutes) { return (minutes / 60) + ":" + (minutes % 60).ToString("00"); }

        public static CompanionSettings Validate(JObject patch, CompanionSettings current, bool memoryAvailable)
        {
            var next = current.Copy();
            if (patch == null) throw new MemoryException("invalid", "缺少陪伴设置。");
            foreach (JProperty property in patch.Properties())
            {
                string key = property.Name;
                JToken value = property.Value;
                switch (key)
                {
                    case "enabled": case "quietEnabled": case "greeting": case "motions": case "idleAllowed": case "returning":
                    case "break": case "progress": case "followUp":
                        if (value.Type != JTokenType.Boolean) throw new MemoryException("invalid", "开关设置格式无效。");
                        bool on = (bool)value;
                        if (key == "enabled") next.Enabled = on;
                        else if (key == "quietEnabled") next.QuietEnabled = on;
                        else if (key == "greeting") next.Greeting = on;
                        else if (key == "motions") next.Motions = on;
                        else if (key == "idleAllowed") next.IdleAllowed = on;
                        else if (key == "returning") next.Returning = on;
                        else if (key == "break") next.Break = on;
                        else if (key == "progress") next.Progress = on;
                        else next.FollowUp = on;
                        break;
                    case "frequency":
                        if (!CompanionSettings.Frequencies.Contains(value.ToString())) throw new MemoryException("invalid", "频率档位无效。");
                        next.Frequency = value.ToString();
                        break;
                    case "quietStart": case "quietEnd":
                        int minute = Minutes(value.ToString());
                        if (minute < 0) throw new MemoryException("invalid", "安静时段需要是 H:mm 格式。");
                        if (key == "quietStart") next.QuietStart = minute; else next.QuietEnd = minute;
                        break;
                    case "breakMinutes":
                        if (value.Type != JTokenType.Integer || !CompanionSettings.BreakChoices.Contains((int)value)) throw new MemoryException("invalid", "休息阈值无效。");
                        next.BreakMinutes = (int)value;
                        break;
                    case "wrapUpMinute":
                        if (value.Type != JTokenType.Integer || (int)value < 0 || (int)value > 1439) throw new MemoryException("invalid", "收工时刻无效。");
                        next.WrapUpMinute = (int)value;
                        break;
                    default: throw new MemoryException("invalid", "未知的陪伴设置项。");
                }
            }
            if (next.QuietStart == next.QuietEnd) throw new MemoryException("invalid", "安静时段的起止时间不能相同。");
            if (!next.IdleAllowed) { next.Break = false; next.Returning = false; }
            if (!memoryAvailable) next.FollowUp = false;
            return next;
        }

        public bool Quiet(CompanionState state, CompanionInput input)
        {
            var settings = state.Settings;
            int local = input.LocalNow.Hour * 60 + input.LocalNow.Minute;
            return settings.QuietEnabled && (settings.QuietStart < settings.QuietEnd
                ? local >= settings.QuietStart && local < settings.QuietEnd
                : local >= settings.QuietStart || local < settings.QuietEnd);
        }

        public static bool Paused(CompanionState state, DateTime now)
        {
            return state.PausedManual || state.PausedUntilUtc > now;
        }

        // Low-frequency idle sampling. Gaps longer than 30 seconds are discarded, never back-filled.
        public void Sample(CompanionState state, CompanionInput input)
        {
            var live = Live;
            if (input.LastPetInteractionUtc != null && (live.LastInteractionUtc == null || input.LastPetInteractionUtc > live.LastInteractionUtc))
                live.LastInteractionUtc = input.LastPetInteractionUtc;
            bool present = Present(state, input, false);
            if (present) { if (live.PresentSinceUtc == null) live.PresentSinceUtc = input.NowUtc; }
            else live.PresentSinceUtc = null;
            if (!state.Settings.Enabled || !state.Settings.IdleAllowed)
            {
                live.UseSeconds = 0; live.Sampling = false; live.Away = false; live.ReturnAtUtc = null;
                return;
            }
            if (input.Locked || input.Suspended || input.Idle == null) { live.UseSeconds = 0; live.Sampling = false; live.Away = false; return; }
            double idle = input.Idle.Value.TotalSeconds;
            if (!live.Sampling || (input.NowUtc - live.LastSampleUtc).TotalSeconds > 30)
            {
                live.Sampling = true; live.LastSampleUtc = input.NowUtc; live.UseSeconds = 0;
            }
            else if ((input.NowUtc - live.LastSampleUtc).TotalSeconds >= 15)
            {
                double gap = (input.NowUtc - live.LastSampleUtc).TotalSeconds;
                live.LastSampleUtc = input.NowUtc;
                if (idle < 120) { if (live.UseSeconds == 0) live.Segment = Guid.NewGuid().ToString("N"); live.UseSeconds += Math.Min(gap, 15); }
                else if (idle < 300) { }
                else { live.UseSeconds = 0; }
            }
            if (idle >= 1800) { if (!live.Away) { live.Away = true; live.ReturnAtUtc = null; } }
            else if (live.Away && idle < 120) { live.Away = false; live.ReturnAtUtc = input.NowUtc; }
            if (idle >= 5 && idle < 120) { if (live.PresentSinceUtc == null) live.PresentSinceUtc = input.NowUtc; }
            else live.PresentSinceUtc = null;
        }

        public bool Present(CompanionState state, CompanionInput input, bool needsIdle)
        {
            if (!state.Settings.IdleAllowed)
                return !needsIdle && Live.LastInteractionUtc != null && (input.NowUtc - Live.LastInteractionUtc.Value).TotalSeconds is var since && since >= 5 && since < 120;
            return Live.PresentSinceUtc != null;
        }

        private bool KeyUsed(CompanionState state, string key, DateTime now)
        {
            DateTime used;
            return state.UsedKeys.TryGetValue(key, out used) && (now - used).TotalHours < 36;
        }

        private void Roll(CompanionState state, CompanionInput input)
        {
            string day = input.LocalNow.ToString("yyyy-MM-dd", CultureInfo.InvariantCulture);
            if (state.Day != day) { state.Day = day; state.DayCount = 0; }
            state.Recent.RemoveAll(t => (input.NowUtc - t).TotalHours >= 24 || t > input.NowUtc);
            foreach (string key in state.UsedKeys.Keys.Where(k => (input.NowUtc - state.UsedKeys[k]).TotalHours >= 36).ToList()) state.UsedKeys.Remove(key);
            state.Deliveries.RemoveAll(d => (input.NowUtc - d.AtUtc).TotalHours >= 36 && d.State != "reserved" && d.State != "shown" && d.State != "snoozed");
            if (state.Deliveries.Count > MaxHistory) state.Deliveries.RemoveRange(0, state.Deliveries.Count - MaxHistory);
        }

        public Decision Evaluate(CompanionState state, CompanionInput input)
        {
            var s = state.Settings;
            DateTime now = input.NowUtc;
            Roll(state, input);
            if (!s.Enabled) return new Decision(null, "disabled");
            if (state.LastShownUtc > now) return new Decision(null, "clockRollback");
            if (Paused(state, now)) return new Decision(null, "paused");
            if (state.MutedUntilUtc > now) return new Decision(null, "muted");
            if (Quiet(state, input)) return new Decision(null, "quiet");
            if (input.Locked) return new Decision(null, "locked");
            if (input.Suspended) return new Decision(null, "suspended");
            if (input.Presentation) return new Decision(null, "presentation");
            if ((input.PetBits & 0x40) != 0) return new Decision(null, "staleState");
            // Bit 0 must say visible; dragging/menu, fullscreen and capture/through all keep the companion silent.
            if ((input.PetBits & 0x0F) != 0x01) return new Decision(null, "petBusy");
            if (input.Fullscreen) return new Decision(null, "fullscreen");
            if ((now - input.SnapshotUtc).TotalSeconds > SnapshotMaxSeconds || (now - input.PetUtc).TotalSeconds > SnapshotMaxSeconds)
                return new Decision(null, "staleState");
            if (now < input.ReadyUtc.AddSeconds(60)) return new Decision(null, "settling");
            if (input.PanelVisible || input.ModelBusy) return new Decision(null, "busy");
            if (input.AlertCount > 0 || input.Focus != "none")
            {
                state.QuietAfterUtc = now.AddMinutes(10);
                return new Decision(null, "focusBusy");
            }
            if (state.QuietAfterUtc > now) return new Decision(null, "quietAfter");
            if (input.NextAlertUtc != null && input.NextAlertUtc.Value > now && (input.NextAlertUtc.Value - now).TotalMinutes < 2) return new Decision(null, "alertSoon");
            if (!Present(state, input, s.IdleAllowed)) return new Decision(null, "absent");

            Candidate candidate = null;
            if (state.Pending != null && now >= state.Pending.DueUtc)
            {
                var p = state.Pending;
                bool authorized = RuleAllowed(state, p.Rule, input, now);
                if (!authorized || now >= p.ExpiresUtc) { state.Pending = null; return new Decision(null, "expired"); }
                candidate = FromDelivery(p, now);
            }
            else if (state.Pending == null)
            {
                candidate = Pick(state, input, now);
            }
            else return new Decision(null, "snoozed");
            if (candidate == null) return new Decision(null, "none");
            if (now >= candidate.ExpiresUtc) return new Decision(null, "expired");

            if (!candidate.Resumed)
            {
                if (state.DayCount >= s.DailyCap) return new Decision(null, "exhausted");
                if (state.Recent.Count >= s.DailyCap) return new Decision(null, "exhausted");
                if (state.LastShownUtc != null && (now - state.LastShownUtc.Value).TotalMinutes < s.CooldownMinutes) return new Decision(null, "cooldown");
                if (KeyUsed(state, candidate.Key, now)) return new Decision(null, "duplicate");
            }
            RuleStat stat;
            if (state.Stats.TryGetValue(candidate.Rule, out stat) && stat.PausedUntilUtc > now) return new Decision(null, "rulePaused");
            if (candidate.FollowUpId != null && (!input.MemoryEnabled || !s.FollowUp)) return new Decision(null, "unauthorized");
            return new Decision(candidate, "ok");
        }

        private bool RuleAllowed(CompanionState state, string rule, CompanionInput input, DateTime now)
        {
            switch (rule)
            {
                case "followUp": return state.Settings.FollowUp && input.MemoryEnabled;
                case "wrapUp": return state.Settings.Progress;
                case "break": return state.Settings.Break && state.Settings.IdleAllowed && !input.MoveReminder;
                case "milestone": return state.Settings.Progress;
                case "return": return state.Settings.Returning && state.Settings.IdleAllowed;
                case "greeting": return state.Settings.Greeting;
                default: return false;
            }
        }

        private Candidate FromDelivery(Delivery d, DateTime now)
        {
            return new Candidate { Rule = d.Rule, Key = d.Key, Target = d.Target, Title = Title(d.Rule), Text = Text(d.Rule), ExpiresUtc = d.ExpiresUtc,
                FollowUpId = d.FollowUpId, ItemVersion = d.ItemVersion, Motion = Motion(d.Rule), Resumed = true, CanSnooze = false, DeliveryId = d.Id };
        }

        private Candidate Pick(CompanionState state, CompanionInput input, DateTime now)
        {
            var s = state.Settings;
            var live = Live;
            string day = input.LocalNow.ToString("yyyy-MM-dd", CultureInfo.InvariantCulture);
            int local = input.LocalNow.Hour * 60 + input.LocalNow.Minute;
            bool wrapWindow = s.Progress && local >= s.WrapUpMinute && local < s.WrapUpMinute + 60;
            if (s.FollowUp && input.MemoryEnabled && input.Due.Count > 0)
            {
                FollowUp due = input.Due[0];
                if (due.UntilUtc > now)
                    return new Candidate { Rule = "followUp", Key = "followUp/" + due.FollowUpId.ToString("D"), Target = "followUp", ExpiresUtc = due.UntilUtc,
                        FollowUpId = due.FollowUpId, ItemVersion = due.ItemVersion, Motion = MotionSmile, CanSnooze = true };
            }
            if (wrapWindow && input.CompletedToday >= 1)
                return new Candidate { Rule = "wrapUp", Key = "wrapUp/" + day, Target = "wrapUp", ExpiresUtc = input.LocalNow.Date.AddMinutes(s.WrapUpMinute + 60).ToUniversalTime(), Motion = MotionWave, CanSnooze = true };
            if (RuleAllowed(state, "break", input, now) && live.UseSeconds >= s.BreakMinutes * 60)
                return new Candidate { Rule = "break", Key = "break/" + live.Segment, Target = "break", ExpiresUtc = now.AddMinutes(15), Motion = MotionDrink, CanSnooze = true };
            if (!wrapWindow && RuleAllowed(state, "milestone", input, now))
            {
                if (live.BaselineCompleted < 0) live.BaselineCompleted = input.CompletedToday;
                if (input.CompletedToday >= 3 && live.BaselineCompleted < 3) live.MilestoneAtUtc = now;
                live.BaselineCompleted = input.CompletedToday;
                if (live.MilestoneAtUtc != null && (now - live.MilestoneAtUtc.Value).TotalMinutes < 10)
                    return new Candidate { Rule = "milestone", Key = "milestone/" + day, Target = "completed", ExpiresUtc = live.MilestoneAtUtc.Value.AddMinutes(10), Motion = MotionSmile, CanSnooze = true };
                live.MilestoneAtUtc = null;
            }
            if (live.ReturnAtUtc != null && RuleAllowed(state, "return", input, now))
            {
                double since = (now - live.ReturnAtUtc.Value).TotalSeconds;
                if (since >= 30 && since < 300 && !KeyUsed(state, "return/" + day, now) && !KeyUsed(state, "greeting/" + day, now))
                    return new Candidate { Rule = "return", Key = "return/" + day, Target = "home", ExpiresUtc = live.ReturnAtUtc.Value.AddMinutes(5), Motion = MotionWave, CanSnooze = true };
                if (since >= 300) live.ReturnAtUtc = null;
            }
            if (local >= 8 * 60 && local < 11 * 60 && RuleAllowed(state, "greeting", input, now) && live.PresentSinceUtc != null &&
                (now - live.PresentSinceUtc.Value).TotalSeconds >= 60 && !KeyUsed(state, "greeting/" + day, now))
                return new Candidate { Rule = "greeting", Key = "greeting/" + day, Target = "today", ExpiresUtc = input.LocalNow.Date.AddHours(11).ToUniversalTime(), Motion = MotionWave, CanSnooze = false };
            return null;
        }

        // The page only ever receives a rule name; wording stays on this side of the bridge.
        public static string Title(string rule)
        {
            switch (rule)
            {
                case "greeting": return "旺仔 · 早安";
                case "return": return "旺仔 · 欢迎回来";
                case "break": return "旺仔 · 休息一下";
                case "milestone": return "旺仔 · 今天的进展";
                case "followUp": return "旺仔 · 想回头问问你";
                default: return "旺仔 · 收工整理";
            }
        }

        public static string Text(string rule)
        {
            switch (rule)
            {
                case "greeting": return "早上好，想看看今天的安排吗？";
                case "return": return "欢迎回来。要继续刚才的事吗？";
                case "break": return "要不要停一下，活动活动？";
                case "milestone": return "刚完成了几件事，辛苦啦。";
                case "followUp": return "有件你想让我回头问的事，现在方便聊吗？";
                default: return "想把今天完成的事整理一下吗？";
            }
        }

        public static int Motion(string rule)
        {
            return rule == "break" ? MotionDrink : rule == "greeting" || rule == "return" || rule == "wrapUp" ? MotionWave : MotionSmile;
        }

        public void Reserved(CompanionState state, Candidate c, DateTime now)
        {
            state.Deliveries.Add(new Delivery { Id = c.DeliveryId, Rule = c.Rule, Key = c.Key, State = "reserved", Target = c.Target, AtUtc = now,
                ExpiresUtc = c.ExpiresUtc, FollowUpId = c.FollowUpId, ItemVersion = c.ItemVersion, Resumed = c.Resumed });
        }

        public void Shown(CompanionState state, string id, DateTime now, DateTime localNow)
        {
            var d = state.Deliveries.FirstOrDefault(x => x.Id == id);
            if (d == null) return;
            d.State = "shown";
            state.LastShownUtc = now;
            if (d.Resumed && state.Pending != null && state.Pending.Id == id) state.Pending = null;
            if (!d.Resumed)
            {
                state.UsedKeys[d.Key] = now;
                state.Recent.Add(now);
                Roll(state, new CompanionInput { NowUtc = now, LocalNow = localNow });
                state.DayCount++;
            }
        }

        // Returns the follow-up outcome for the memory source, if any.
        public string Feedback(CompanionState state, string id, string action, DateTime now, DateTime localNow)
        {
            var d = state.Deliveries.FirstOrDefault(x => x.Id == id);
            if (d == null || (d.State != "shown" && d.State != "reserved")) return null;
            if (d.State == "shown" && !d.Resumed)
            {
                var stat = state.Stats.TryGetValue(d.Rule, out var existing) ? existing : new RuleStat();
                if (action == "timeout")
                {
                    stat.IgnoredStreak++;
                    if (stat.IgnoredStreak >= 2) { stat.PausedUntilUtc = now.AddDays(7); stat.IgnoredStreak = 0; }
                }
                else stat.IgnoredStreak = 0;
                state.Stats[d.Rule] = stat;
            }
            string outcome = action == "opened" ? "opened" : action == "closed" || action == "muted" ? "dismissed" : null;
            if (action == "snooze" && d.State == "shown" && !d.Resumed)
            {
                d.State = "snoozed";
                d.Resumed = true;
                state.Pending = new Delivery { Id = Guid.NewGuid().ToString("N"), Rule = d.Rule, Key = d.Key, Target = d.Target, AtUtc = now, ExpiresUtc = d.ExpiresUtc, DueUtc = now.AddMinutes(15),
                    FollowUpId = d.FollowUpId, ItemVersion = d.ItemVersion, Resumed = true };
                return null;
            }
            if (action == "muted")
            {
                DateTime midnight = localNow.Date.AddDays(1);
                state.MutedUntilUtc = midnight.ToUniversalTime();
                if (state.Pending != null) { state.Pending.State = "cancelled"; state.Pending = null; }
            }
            d.State = action;
            d.Feedback = action;
            if (state.Pending != null && state.Pending.Id == id) state.Pending = null;
            return d.FollowUpId == null ? null : outcome;
        }

        public void Withdraw(CompanionState state, string id)
        {
            var d = state.Deliveries.FirstOrDefault(x => x.Id == id);
            if (d == null) return;
            if (d.State == "reserved") { state.Deliveries.Remove(d); return; }
            if (d.State == "shown") { d.State = "preempted"; d.Feedback = "preempted"; }
        }

        public void Cancel(CompanionState state, DateTime now)
        {
            state.Deliveries.RemoveAll(d => d.State == "reserved" || d.State == "shown");
            state.Pending = null;
            state.LastShownUtc = null;
        }

        public JObject Summary(CompanionState state)
        {
            return new JObject {
                ["enabled"] = state.Settings.Enabled, ["frequency"] = state.Settings.Frequency,
                ["quietEnabled"] = state.Settings.QuietEnabled, ["quietStart"] = Clock(state.Settings.QuietStart), ["quietEnd"] = Clock(state.Settings.QuietEnd),
                ["greeting"] = state.Settings.Greeting, ["returning"] = state.Settings.Returning, ["break"] = state.Settings.Break,
                ["progress"] = state.Settings.Progress, ["followUp"] = state.Settings.FollowUp, ["motions"] = state.Settings.Motions,
                ["idleAllowed"] = state.Settings.IdleAllowed, ["breakMinutes"] = state.Settings.BreakMinutes, ["wrapUpMinute"] = Clock(state.Settings.WrapUpMinute),
                ["paused"] = Paused(state, DateTime.UtcNow), ["muted"] = state.MutedUntilUtc > DateTime.UtcNow, ["memoryAvailable"] = MemoryAvailable
            };
        }
    }
}

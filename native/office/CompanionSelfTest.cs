using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using Newtonsoft.Json.Linq;

namespace Wangzai.Office
{
    // Replays the acceptance rules against the pure engine with a fake clock.
    // Nothing here touches a window, the real timer or a user profile.
    internal static class CompanionSelfTest
    {
        private static int passed;
        private static void Check(bool ok, string what)
        {
            if (!ok) throw new InvalidOperationException(what);
            passed++;
        }

        private sealed class Desk
        {
            public readonly CompanionEngine Engine = new CompanionEngine { MemoryAvailable = true };
            public CompanionState State = new CompanionState { Settings = new CompanionSettings { Enabled = true, IdleAllowed = true, Greeting = true } };
            public DateTime Local = new DateTime(2027, 3, 2, 9, 0, 0, DateTimeKind.Local);
            public TimeSpan? Idle = TimeSpan.FromSeconds(10);
            public int Completed, PetBits = 1;
            public bool Suspended, Locked, ModelBusy, MoveReminder, PanelVisible, Fullscreen, Presentation;
            public string Focus = "none";
            public DateTime Ready = DateTime.MinValue;
            public IList<FollowUp> Due = new FollowUp[0];

            public DateTime Utc { get { return Local.ToUniversalTime(); } }
            public CompanionInput Input()
            {
                return new CompanionInput {
                    NowUtc = Utc, LocalNow = Local, ReadyUtc = Ready == DateTime.MinValue ? Utc.AddHours(-1) : Ready, SnapshotUtc = Utc, PetUtc = Utc,
                    CompletedToday = Completed, PetBits = PetBits, Idle = Idle, Suspended = Suspended, Locked = Locked, ModelBusy = ModelBusy,
                    MoveReminder = MoveReminder, Due = Due, MemoryEnabled = true, PanelVisible = PanelVisible, Fullscreen = Fullscreen, Presentation = Presentation, Focus = Focus
                };
            }
            public Decision Step(int seconds = 15)
            {
                Local = Local.AddSeconds(seconds);
                Engine.Sample(State, Input());
                return Engine.Evaluate(State, Input());
            }
            public Decision At(int hour, int minute)
            {
                Local = new DateTime(Local.Year, Local.Month, Local.Day, hour, minute, 0, DateTimeKind.Local);
                Engine.Sample(State, Input());
                return Engine.Evaluate(State, Input());
            }
            public void Show(Decision d)
            {
                Engine.Reserved(State, d.Candidate, Utc);
                Engine.Shown(State, d.Candidate.DeliveryId, Utc, Local);
            }
        }

        public static int Run()
        {
            try
            {
                // C01: a fresh install stays silent and a settings patch is validated.
                var fresh = new Desk { State = new CompanionState() };
                Check(fresh.Step().Reason == "disabled", "C01 companion is off by default");
                Fails(() => CompanionEngine.Validate(new JObject { ["quietStart"] = "8:00", ["quietEnd"] = "8:00" }, new CompanionSettings(), true), "equal quiet bounds are refused");
                Fails(() => CompanionEngine.Validate(new JObject { ["frequency"] = "often" }, new CompanionSettings(), true), "unknown frequency is refused");
                Fails(() => CompanionEngine.Validate(new JObject { ["breakMinutes"] = 30 }, new CompanionSettings(), true), "unknown break threshold is refused");
                Fails(() => CompanionEngine.Validate(new JObject { ["enabled"] = "yes" }, new CompanionSettings(), true), "non-boolean switches are refused");
                var withoutIdle = CompanionEngine.Validate(new JObject { ["idleAllowed"] = false, ["break"] = true, ["returning"] = true }, new CompanionSettings(), true);
                Check(!withoutIdle.Break && !withoutIdle.Returning, "idle-dependent scenes switch off without consent");
                Check(!CompanionEngine.Validate(new JObject { ["followUp"] = true }, new CompanionSettings(), false).FollowUp, "follow-up needs a memory service");

                // C02: greeting needs a minute of confirmed presence, once a day, surviving restarts.
                var greet = new Desk();
                greet.Engine.Live.PresentSinceUtc = greet.Utc.AddSeconds(-59);
                greet.Ready = greet.Utc.AddSeconds(-120);
                Check(greet.Step(0).Candidate == null, "C02 no greeting before 60 seconds of presence");
                greet.Engine.Live.PresentSinceUtc = greet.Utc.AddSeconds(-61);
                Decision morning = greet.Step(0);
                Check(morning.Candidate?.Rule == "greeting" && morning.Candidate.Target == "today", "C02 greeting appears after 60 seconds");
                greet.Show(morning);
                Check(greet.Step().Candidate == null, "C02 the greeting is not repeated");
                var restarted = new Desk { State = greet.State };
                restarted.Engine.Live.PresentSinceUtc = restarted.Utc.AddMinutes(-5);
                Check(restarted.Step(0).Candidate == null, "C02 a restart does not replay the greeting");
                Check(greet.At(7, 59).Candidate == null && greet.At(11, 0).Candidate == null, "C02 greetings stay inside 08:00-11:00");

                // C03: returning needs at least 30 minutes away, then 30 seconds of activity.
                var back = new Desk { State = new CompanionState { Settings = new CompanionSettings { Enabled = true, IdleAllowed = true, Returning = true } } };
                back.Idle = TimeSpan.FromMinutes(29);
                back.Step();
                back.Idle = TimeSpan.FromSeconds(5);
                back.Step();
                Check(back.Engine.Live.ReturnAtUtc == null && back.Step(31).Candidate == null, "C03 29 minutes away is not a return");
                back.Idle = TimeSpan.FromMinutes(31);
                back.Step();
                back.Idle = TimeSpan.FromSeconds(5);
                Decision early = back.Step(29);
                Check(early.Candidate == null, "C03 the return waits for 30 seconds of activity");
                Decision returned = back.Step(31);
                Check(returned.Candidate?.Rule == "return" && returned.Candidate.Target == "home", "C03 a return greeting forms after 30 seconds");
                back.Show(returned);
                Check(back.Step(300).Candidate == null, "C03 the return greeting is not repeated that day");
                var noIdle = new Desk { State = new CompanionState { Settings = new CompanionSettings { Enabled = true, IdleAllowed = false, Returning = true } }, Idle = null };
                noIdle.Idle = TimeSpan.FromMinutes(40);
                noIdle.Step();
                noIdle.Idle = TimeSpan.FromSeconds(5);
                Check(noIdle.Step(60).Candidate == null, "C03 without idle consent there is no return detection");

                // C04: continuous use pauses under 2-5 minutes idle and resets at 5 minutes or on sleep.
                var desk = new Desk { State = new CompanionState { Settings = new CompanionSettings { Enabled = true, IdleAllowed = true, Break = true, Greeting = false } } };
                for (int i = 0; i < 100; i++) desk.Step();
                desk.Idle = TimeSpan.FromMinutes(3);
                for (int i = 0; i < 8; i++) desk.Step();
                double paused = desk.Engine.Live.UseSeconds;
                desk.Idle = TimeSpan.FromSeconds(5);
                for (int i = 0; i < 100; i++) desk.Step();
                Check(desk.Engine.Live.UseSeconds > paused, "C04 a 3 minute pause stops counting but keeps the segment");
                desk.Idle = TimeSpan.FromMinutes(5);
                desk.Step();
                Check(desk.Engine.Live.UseSeconds == 0, "C04 five minutes away resets the continuous segment");
                desk.Idle = TimeSpan.FromSeconds(5);
                for (int i = 0; i < 80; i++) desk.Step();
                desk.Suspended = true; desk.Step(); desk.Suspended = false;
                Check(desk.Engine.Live.UseSeconds == 0, "C04 sleep resets the continuous segment");
                desk.MoveReminder = true;
                for (int i = 0; i < 250 && desk.Engine.Live.UseSeconds < 3600; i++) desk.Step();
                Check(desk.Engine.Live.UseSeconds >= 3600 && desk.Step().Candidate == null, "C04 the break scene yields to the existing move reminder");
                desk.MoveReminder = false;
                Decision breakable = desk.Step();
                Check(breakable.Candidate?.Rule == "break" && breakable.Candidate.Target == "break" && breakable.Candidate.Motion == CompanionEngine.MotionDrink, "C04 a break suggestion appears at the threshold");

                // C05: the milestone fires once when the third completion lands, not on edits or re-checks.
                var milestone = new Desk { State = new CompanionState { Settings = new CompanionSettings { Enabled = true, IdleAllowed = true, Progress = true, Greeting = false } } };
                milestone.Completed = 2; milestone.Step();
                milestone.Completed = 3;
                Decision third = milestone.Step();
                Check(third.Candidate?.Rule == "milestone", "C05 the third completion is a milestone");
                milestone.Show(third);
                milestone.Completed = 2; milestone.Step();
                milestone.Completed = 3;
                Check(milestone.Step().Candidate == null, "C05 unchecking and re-checking does not replay the milestone");
                var upgraded = new Desk { State = new CompanionState { Settings = new CompanionSettings { Enabled = true, IdleAllowed = true, Progress = true, Greeting = false } } };
                upgraded.Completed = 5; upgraded.Step();
                Check(upgraded.Step().Candidate == null, "C05 old completed items only set the baseline");

                // C06: wrap-up needs a completion inside the window and is shown once.
                var wrap = new Desk { State = new CompanionState { Settings = new CompanionSettings { Enabled = true, IdleAllowed = true, Progress = true, Greeting = false } } };
                wrap.Completed = 0;
                Check(wrap.At(18, 0).Candidate == null, "C06 no wrap-up without a completion");
                wrap.Completed = 1;
                Decision wrapUp = wrap.At(18, 5);
                Check(wrapUp.Candidate?.Rule == "wrapUp" && wrapUp.Candidate.Target == "wrapUp", "C06 the wrap-up suggestion appears in the window");
                wrap.Show(wrapUp);
                Check(wrap.At(18, 30).Candidate == null && wrap.At(19, 0).Candidate == null, "C06 the wrap-up is shown once and expires after an hour");

                // C07: follow-ups outrank other rules; formal reminders preempt and leave a quiet period.
                var busy = new Desk { State = new CompanionState { Settings = new CompanionSettings { Enabled = true, IdleAllowed = true, Progress = true, FollowUp = true, Greeting = true } } };
                busy.Due = new[] { new FollowUp { FollowUpId = Guid.NewGuid(), ItemVersion = 1, FromUtc = busy.Utc.AddMinutes(-1), UntilUtc = busy.Utc.AddHours(2) } };
                busy.Completed = 1;
                Decision chosen = busy.At(9, 0);
                Check(chosen.Candidate?.Rule == "followUp" && chosen.Candidate.Motion == CompanionEngine.MotionSmile, "C07 an authorized follow-up outranks greetings");
                var reminder = new Desk { State = busy.State, Completed = 1 };
                reminder.Due = busy.Due;
                reminder.Engine.Live.PresentSinceUtc = reminder.Utc.AddMinutes(-5);
                var blocked = reminder.Input();
                blocked.AlertCount = 1;
                reminder.Engine.Evaluate(reminder.State, blocked);
                Decision afterAlert = reminder.Engine.Evaluate(reminder.State, reminder.Input());
                Check(afterAlert.Reason == "quietAfter", "C07 formal reminders leave ten quiet minutes");
                reminder.Local = reminder.Local.AddMinutes(11);
                Check(reminder.Engine.Evaluate(reminder.State, reminder.Input()).Candidate?.Rule == "followUp", "C07 the follow-up resumes after the quiet period");
                var noMemory = new Desk { State = new CompanionState { Settings = new CompanionSettings { Enabled = true, IdleAllowed = true, FollowUp = true } } };
                noMemory.Due = busy.Due;
                noMemory.State.Settings.FollowUp = false;
                Check(noMemory.Step(0).Candidate == null, "C13 without the follow-up switch nothing is guessed");

                // C08: work, input and environment states each block a display.
                var guards = new Desk { State = new CompanionState { Settings = new CompanionSettings { Enabled = true, IdleAllowed = true, Greeting = true } } };
                guards.Engine.Live.PresentSinceUtc = guards.Utc.AddMinutes(-5);
                Check(guards.Step(0).Candidate != null, "C08 the control case can display");
                foreach (Action<Desk> block in new Action<Desk>[] {
                    d => d.Focus = "running", d => d.Focus = "paused", d => { d.ModelBusy = true; }, d => { d.PanelVisible = true; },
                    d => d.PetBits = 0x02, d => d.PetBits = 0x04, d => d.PetBits = 0x08, d => d.Locked = true, d => d.Suspended = true,
                    d => { d.Fullscreen = true; }, d => { d.Presentation = true; }, d => d.PetBits = 0x40 })
                {
                    var probe = new Desk { State = Json.Clone(guards.State), PetBits = guards.PetBits };
                    probe.Engine.Live.PresentSinceUtc = probe.Utc.AddMinutes(-5);
                    block(probe);
                    Check(probe.Engine.Evaluate(probe.State, probe.Input()).Candidate == null, "C08 a blocking state prevents display");
                }
                var soft = new Desk { State = Json.Clone(guards.State), PetBits = 0x11 };
                soft.Engine.Live.PresentSinceUtc = soft.Utc.AddMinutes(-5);
                var softDecision = soft.Engine.Evaluate(soft.State, soft.Input());
                Check(softDecision.Candidate != null, "C08 motion restrictions only suppress the animation");
                var stale = new Desk { State = Json.Clone(guards.State) };
                stale.Engine.Live.PresentSinceUtc = stale.Utc.AddMinutes(-5);
                var old = stale.Input(); old.SnapshotUtc = old.SnapshotUtc.AddSeconds(-4);
                Check(stale.Engine.Evaluate(stale.State, old).Reason == "staleState", "C14 a stale page summary keeps the companion silent");

                // C09: quiet hours are half-open and survive midnight; a rolled-back clock stops displays.
                var night = new Desk { State = new CompanionState { Settings = new CompanionSettings { Enabled = true, IdleAllowed = true, Greeting = true, Progress = true } }, Completed = 1 };
                Check(night.At(21, 59).Reason != "quiet" && night.At(22, 0).Reason == "quiet" && night.At(23, 30).Reason == "quiet", "C09 quiet hours start at 22:00");
                night.Local = night.Local.AddDays(1);
                Check(night.At(7, 59).Reason == "quiet" && night.At(8, 0).Reason != "quiet", "C09 quiet hours end at 08:00");
                var rolled = new Desk { State = Json.Clone(guards.State) };
                rolled.State.LastShownUtc = rolled.Utc.AddMinutes(5);
                Check(rolled.Step(0).Reason == "clockRollback", "C09 a rolled-back clock stops new displays");

                // C10: daily and rolling budgets, cooldown, and persistence across a restart.
                var budget = new Desk { State = new CompanionState { Settings = new CompanionSettings { Enabled = true, IdleAllowed = true, Greeting = true, Progress = true, FollowUp = true } } };
                budget.Local = new DateTime(2027, 3, 2, 9, 0, 0, DateTimeKind.Local);
                budget.Engine.Live.PresentSinceUtc = budget.Utc.AddMinutes(-5);
                budget.Due = new[] { new FollowUp { FollowUpId = Guid.NewGuid(), ItemVersion = 1, FromUtc = budget.Utc.AddHours(-1), UntilUtc = budget.Utc.AddHours(12) } };
                Decision first = budget.Step(0);
                Check(first.Candidate?.Rule == "followUp", "C10 09:00 the follow-up is chosen first");
                budget.Show(first);
                budget.Local = new DateTime(2027, 3, 2, 9, 40, 0, DateTimeKind.Local);
                budget.Completed = 3;
                Check(budget.Step(0).Reason == "cooldown", "C10 09:40 is held back by the cooldown");
                budget.Local = new DateTime(2027, 3, 2, 12, 0, 0, DateTimeKind.Local);
                budget.Due = new[] { new FollowUp { FollowUpId = Guid.NewGuid(), ItemVersion = 1, FromUtc = budget.Utc.AddMinutes(-1), UntilUtc = budget.Utc.AddHours(1) } };
                budget.Show(budget.Step(0));
                budget.Local = new DateTime(2027, 3, 2, 18, 0, 0, DateTimeKind.Local);
                budget.Show(budget.Step(0));
                budget.Local = new DateTime(2027, 3, 2, 20, 30, 0, DateTimeKind.Local);
                budget.Due = new[] { new FollowUp { FollowUpId = Guid.NewGuid(), ItemVersion = 1, FromUtc = budget.Utc.AddMinutes(-1), UntilUtc = budget.Utc.AddHours(1) } };
                Check(budget.Step(0).Reason == "exhausted", "C10 20:30 is held back by the daily cap");
                var nextDay = new Desk { State = budget.State };
                nextDay.Local = new DateTime(2027, 3, 3, 8, 30, 0, DateTimeKind.Local);
                nextDay.Engine.Live.PresentSinceUtc = nextDay.Utc.AddMinutes(-5);
                nextDay.Due = new[] { new FollowUp { FollowUpId = Guid.NewGuid(), ItemVersion = 1, FromUtc = nextDay.Utc, UntilUtc = nextDay.Utc.AddHours(1) } };
                Check(nextDay.Step(0).Reason == "exhausted", "C10 the rolling window still holds the next morning");
                nextDay.Local = new DateTime(2027, 3, 3, 12, 1, 0, DateTimeKind.Local);
                nextDay.Due = new[] { new FollowUp { FollowUpId = Guid.NewGuid(), ItemVersion = 1, FromUtc = nextDay.Utc.AddMinutes(-1), UntilUtc = nextDay.Utc.AddHours(1) } };
                Check(nextDay.Step(0).Candidate != null, "C10 a slot frees once the oldest display leaves the rolling window");

                // C11: one snooze per event, exempt from the budget, and never re-snoozed.
                var snooze = new Desk { State = new CompanionState { Settings = new CompanionSettings { Enabled = true, IdleAllowed = true, FollowUp = true } } };
                snooze.Engine.Live.PresentSinceUtc = snooze.Utc.AddMinutes(-5);
                snooze.Due = new[] { new FollowUp { FollowUpId = Guid.NewGuid(), ItemVersion = 1, FromUtc = snooze.Utc.AddMinutes(-1), UntilUtc = snooze.Utc.AddHours(2) } };
                Decision original = snooze.Step(0);
                snooze.Engine.Reserved(snooze.State, original.Candidate, snooze.Utc);
                snooze.Engine.Shown(snooze.State, original.Candidate.DeliveryId, snooze.Utc, snooze.Local);
                Check(original.Candidate.CanSnooze, "C11 a long enough window offers snooze");
                snooze.Engine.Feedback(snooze.State, original.Candidate.DeliveryId, "snooze", snooze.Utc, snooze.Local);
                Check(snooze.State.Pending != null && snooze.State.DayCount == 1, "C11 snoozing records one pending retry");
                snooze.Local = snooze.Local.AddMinutes(14);
                Check(snooze.Step(0).Reason == "snoozed", "C11 nothing else appears while a retry is pending");
                snooze.Local = snooze.Local.AddMinutes(2);
                Decision retry = snooze.Step(0);
                Check(retry.Candidate?.Resumed == true && !retry.Candidate.CanSnooze, "C11 the retry appears after fifteen minutes without a second snooze");
                int before = snooze.State.DayCount;
                snooze.Show(retry);
                Check(snooze.State.DayCount == before && snooze.State.Pending == null, "C11 a retry does not consume budget again");
                Check(snooze.Engine.Feedback(snooze.State, retry.Candidate.DeliveryId, "snooze", snooze.Utc, snooze.Local) == null && snooze.State.Pending == null, "C11 a retry cannot be snoozed again");

                // C12: two consecutive timeouts pause a rule for a week; other feedback resets the streak.
                var timeouts = new Desk { State = new CompanionState { Settings = new CompanionSettings { Enabled = true, IdleAllowed = true, FollowUp = true } } };
                timeouts.Engine.Live.PresentSinceUtc = timeouts.Utc.AddMinutes(-5);
                for (int i = 0; i < 2; i++)
                {
                    timeouts.Local = timeouts.Local.AddHours(3);
                    timeouts.Due = new[] { new FollowUp { FollowUpId = Guid.NewGuid(), ItemVersion = 1, FromUtc = timeouts.Utc.AddMinutes(-1), UntilUtc = timeouts.Utc.AddHours(2) } };
                    Decision d = timeouts.Step(0);
                    timeouts.Engine.Reserved(timeouts.State, d.Candidate, timeouts.Utc);
                    timeouts.Engine.Shown(timeouts.State, d.Candidate.DeliveryId, timeouts.Utc, timeouts.Local);
                    timeouts.Engine.Feedback(timeouts.State, d.Candidate.DeliveryId, "timeout", timeouts.Utc, timeouts.Local);
                }
                timeouts.Local = timeouts.Local.AddHours(3);
                timeouts.Due = new[] { new FollowUp { FollowUpId = Guid.NewGuid(), ItemVersion = 1, FromUtc = timeouts.Utc.AddMinutes(-1), UntilUtc = timeouts.Utc.AddHours(2) } };
                Check(timeouts.Step(0).Reason == "rulePaused", "C12 two timeouts pause the follow-up rule");
                timeouts.Local = timeouts.Local.AddDays(8);
                timeouts.Due = new[] { new FollowUp { FollowUpId = Guid.NewGuid(), ItemVersion = 1, FromUtc = timeouts.Utc.AddMinutes(-1), UntilUtc = timeouts.Utc.AddHours(2) } };
                var resumed = timeouts.Step(0);                 Check(resumed.Candidate != null, "C12 the rule resumes after a week");
                var engaged = new Desk { State = new CompanionState { Settings = new CompanionSettings { Enabled = true, IdleAllowed = true, FollowUp = true } } };
                engaged.Engine.Live.PresentSinceUtc = engaged.Utc.AddMinutes(-5);
                engaged.Due = new[] { new FollowUp { FollowUpId = Guid.NewGuid(), ItemVersion = 1, FromUtc = engaged.Utc.AddMinutes(-1), UntilUtc = engaged.Utc.AddHours(30) } };
                Decision opened = engaged.Step(0);
                engaged.Engine.Reserved(engaged.State, opened.Candidate, engaged.Utc);
                engaged.Engine.Shown(engaged.State, opened.Candidate.DeliveryId, engaged.Utc, engaged.Local);
                Check(engaged.Engine.Feedback(engaged.State, opened.Candidate.DeliveryId, "opened", engaged.Utc, engaged.Local) == "opened", "C12 opening marks the follow-up");
                engaged.Local = engaged.Local.AddHours(3);
                engaged.Due = new[] { new FollowUp { FollowUpId = Guid.NewGuid(), ItemVersion = 1, FromUtc = engaged.Utc.AddMinutes(-1), UntilUtc = engaged.Utc.AddHours(2) } };
                Decision mutedDelivery = engaged.Step(0);
                engaged.Engine.Reserved(engaged.State, mutedDelivery.Candidate, engaged.Utc);
                engaged.Engine.Shown(engaged.State, mutedDelivery.Candidate.DeliveryId, engaged.Utc, engaged.Local);
                engaged.Engine.Feedback(engaged.State, mutedDelivery.Candidate.DeliveryId, "muted", engaged.Utc, engaged.Local);
                Check(engaged.State.MutedUntilUtc > engaged.Utc && engaged.State.Stats["followUp"].IgnoredStreak == 0, "C12 muting is not counted as ignoring");
                Check(engaged.Step(0).Reason == "muted", "C12 muting silences the rest of the day");
                var cleared = new Desk { State = engaged.State };
                cleared.Engine.Cancel(cleared.State, cleared.Utc);
                Check(cleared.State.Deliveries.All(d => d.State != "reserved" && d.State != "shown") && cleared.State.LastShownUtc == engaged.Utc, "C08 turning the switch off withdraws the current delivery");

                CheckRecoveryAndRevocation();

                // C16: a week of busy days never exceeds the daily or rolling budget.
                var week = new Desk { State = new CompanionState { Settings = new CompanionSettings { Enabled = true, IdleAllowed = true, Greeting = true, Progress = true, FollowUp = true, Returning = true, Break = true, Frequency = "active" } } };
                var shown = new List<DateTime>();
                for (int day = 0; day < 7; day++)
                {
                    for (int minute = 8 * 60; minute < 22 * 60; minute += 1)
                    {
                        week.Local = new DateTime(2027, 3, 2 + day, 0, 0, 0, DateTimeKind.Local).AddMinutes(minute);
                        week.Engine.Live.PresentSinceUtc = week.Utc.AddMinutes(-5);
                        week.Completed = minute > 10 * 60 ? 4 : 0;
                        week.Due = minute > 9 * 60 ? new[] { new FollowUp { FollowUpId = Guid.NewGuid(), ItemVersion = 1, FromUtc = week.Utc, UntilUtc = week.Utc.AddHours(1) } } : new FollowUp[0];
                        Decision d = week.Engine.Evaluate(week.State, week.Input());
                        if (d.Candidate != null) { week.Show(d); shown.Add(week.Utc); }
                        Check(shown.Count(t => (week.Utc - t).TotalHours < 24 && t <= week.Utc) <= 5 && shown.Count(t => t.Date == week.Utc.Date) <= 5, "C16 budgets hold on day " + (day + 1));
                    }
                }
                Check(shown.Count(t => t.Date == shown[0].Date) == 5 && shown.Count >= 7, "C16 each day uses at most the active cap");

                Console.WriteLine("PASS: companion rules, gating, budgets, snooze, feedback and persistence (" + passed + " checks)");
                return 0;
            }
            catch (Exception e) { Console.Error.WriteLine(e); return 1; }
        }

        private static void CheckRecoveryAndRevocation()
        {
            Desk Example()
            {
                var desk = new Desk { Local = new DateTime(2027, 3, 2, 15, 0, 0, DateTimeKind.Local), Completed = 2 };
                desk.State.Settings.Progress = desk.State.Settings.FollowUp = true;
                desk.Due = new[] { new FollowUp { FollowUpId = Guid.NewGuid(), ItemVersion = 1, FromUtc = desk.Utc, UntilUtc = desk.Utc.AddHours(6) } };
                return desk;
            }
            void Respond(Desk desk, string action)
            {
                var d = desk.Step(0).Candidate;
                desk.Engine.Reserved(desk.State, d, desk.Utc);
                desk.Engine.Shown(desk.State, d.DeliveryId, desk.Utc, desk.Local);
                desk.Engine.Feedback(desk.State, d.DeliveryId, action, desk.Utc, desk.Local);
            }

            var dir = Path.Combine(Path.GetTempPath(), "companion-" + Guid.NewGuid().ToString("N"));
            var file = Path.Combine(dir, CompanionStore.FileName);
            CompanionStore Load() => new CompanionStore(file, b => b, b => b);
            try
            {
                var desk = Example();
                var reserved = desk.Step(0).Candidate;
                Load().Transact(s => {
                    s.Settings = desk.State.Settings;
                    desk.Engine.Reserved(s, reserved, desk.Utc);
                    return true;
                });
                for (int i = 0; i < 2; i++)
                {
                    desk.State = Load().Current;
                    Check(desk.State.DayCount == 1 && desk.State.Recent.Count == 1 &&
                        desk.State.UsedKeys.ContainsKey(reserved.Key) && desk.Step(0).Candidate == null,
                        "C14 recover an uncertain delivery exactly once");
                }
                Check(desk.Step(3 * 3600).Candidate?.Rule == "wrapUp", "C14 recovered visit cannot block wrap-up");
                var retry = Example();
                Respond(retry, "snooze");
                var resumed = retry.Step(900).Candidate;
                Load().Transact(s => {
                    s.Pending = retry.State.Pending;
                    retry.Engine.Reserved(s, resumed, retry.Utc);
                    return true;
                });
                var restored = Load().Current;
                Check(restored.Pending == null && restored.DayCount == 1 && restored.Recent.Count == 1, "C11 recovered retry consumes no second slot");
            }
            finally { if (Directory.Exists(dir)) Directory.Delete(dir, true); }

            var delayed = Example();
            Respond(delayed, "snooze");
            delayed.Locked = true;
            delayed.Step(900);
            delayed.Locked = false;
            Check(delayed.Step(2700).Candidate == null && delayed.State.Pending == null, "C11 snooze cannot be shown an hour later");
            var revoked = Example();
            Respond(revoked, "snooze");
            revoked.Due = new FollowUp[0];
            Check(revoked.Step(60).Candidate == null && revoked.State.Pending == null, "C11 cancel on revocation even before retry");
            Check(revoked.At(18, 0).Candidate?.Rule == "wrapUp", "C11 revoked event does not block other rules");
            var timedOut = Example();
            Respond(timedOut, "timeout");
            Check(timedOut.At(18, 0).Candidate?.Rule == "wrapUp", "C07 duplicate visit does not starve wrap-up");
            var second = new FollowUp { FollowUpId = Guid.NewGuid(), ItemVersion = 1, FromUtc = timedOut.Utc, UntilUtc = timedOut.Utc.AddHours(4) };
            timedOut.Due = new[] { timedOut.Due[0], second };
            Check(timedOut.Step().Candidate?.FollowUpId == second.FollowUpId, "C13 try the second unconsumed visit");
            var invalid = Example();
            invalid.PetBits = 0x41;
            Check(invalid.Step(0).Reason == "staleState", "C08 visibility cannot override invalid desk state");
            var work = Example();
            var overlap = work.Input();
            overlap.AlertCount = 1;
            overlap.PanelVisible = true;
            work.Engine.Evaluate(work.State, overlap);
            Check(work.Step(1).Reason == "quietAfter" && work.Step(599).Candidate == null && work.Step(1).Candidate != null,
                "C07 overlapping reminder and panel preserve the entire quiet period");
            var off = Example();
            off.State.Settings.FollowUp = false;
            for (int i = 0; i < 241; i++) off.Step(15);
            off.State.Settings.Break = true;
            Check(off.Engine.Live.UseSeconds == 0 && off.Step(0).Candidate == null, "C04 disabled break does not accumulate time");
            var busy = Example();
            busy.Due = new FollowUp[0];
            busy.Step(0);
            busy.PanelVisible = true;
            busy.Completed = 3;
            busy.Step(1);
            busy.PanelVisible = false;
            Check(busy.Step(1200).Candidate == null, "C05 do not refresh the milestone window after closing the panel");
            var rollback = Example();
            foreach (int hour in new[] { 9, 12, 18 })
            {
                rollback.Local = rollback.Local.Date.AddHours(hour);
                rollback.Due = new[] { new FollowUp { FollowUpId = Guid.NewGuid(), ItemVersion = 1,
                    FromUtc = rollback.Utc, UntilUtc = rollback.Utc.AddHours(1) } };
                Respond(rollback, "closed");
            }
            Check(rollback.At(8, 0).Reason == "clockRollback" && rollback.State.Recent.Count == 3, "C09 rollback keeps future timestamps");
            rollback.Local = rollback.Local.Date.AddDays(1).AddHours(8.5);
            rollback.Due = new[] { new FollowUp { FollowUpId = Guid.NewGuid(), ItemVersion = 1,
                FromUtc = rollback.Utc, UntilUtc = rollback.Utc.AddHours(1) } };
            Check(rollback.Step(0).Reason == "exhausted" && rollback.Step(1800).Candidate != null,
                "C10 after rollback wait for a full rolling slot");
        }

        private static void Fails(Action action, string what)
        {
            try { action(); }
            catch (MemoryException) { passed++; return; }
            throw new InvalidOperationException(what);
        }
    }
}

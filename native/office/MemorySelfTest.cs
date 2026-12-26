using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Newtonsoft.Json.Linq;

namespace Wangzai.Office
{
    // Exercises the production memory service against a temporary store. The
    // cipher is replaced so the logic runs on any machine; DPAPI itself is
    // covered by the model self test. No real profile or network is used.
    internal static class MemorySelfTest
    {
        private static int passed;
        private static void Check(bool ok, string what)
        {
            if (!ok) throw new InvalidOperationException(what);
            passed++;
        }

        private static MemoryException Fails(Action action, string code, string what)
        {
            try { action(); }
            catch (MemoryException e) { Check(e.Code == code, what + " (got " + e.Code + ": " + e.Message + ")"); return e; }
            throw new InvalidOperationException(what + " (no error)");
        }

        private static JObject Draft(string text, string kind = "preference", string topic = "", string field = "", bool chat = true)
        {
            return new JObject { ["text"] = text, ["kind"] = kind, ["topic"] = topic, ["field"] = field, ["source"] = "manual", ["allowChat"] = chat };
        }

        private static JObject Save(MemoryService service, JObject draft, string id = null, int? version = null)
        {
            var request = new JObject { ["draft"] = draft };
            if (id != null) request["id"] = id;
            if (version != null) request["expectedVersion"] = version;
            return service.ProcessForTest("memory.save", request).GetAwaiter().GetResult();
        }

        public static int Run()
        {
            string dir = Path.Combine(Path.GetTempPath(), "wangzai-memory-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(dir);
            string file = Path.Combine(dir, MemoryStore.FileName);
            try
            {
                var posted = new List<JObject>();
                var gate = new object();
                Action<JObject> post = m => { lock (gate) posted.Add(m); };
                int config = 0;
                using (var service = new MemoryService(post, new MemoryStore(file, b => b, b => b), () => config, n => "http://local", null, null, null))
                {
                    service.Ready("page-1");
                    JObject settings = service.ProcessForTest("memory.settings", new JObject { ["enabled"] = true }).GetAwaiter().GetResult();
                    Check((bool)settings["enabled"] && File.Exists(file), "M02 enabling creates the store");
                    Fails(() => Save(service, Draft("密码：hunter2-secret")), "invalid", "M08 secret-looking text is refused");
                    JObject first = Save(service, Draft("技术问题先给结论，再给步骤", field: "回答格式"));
                    string id = (string)first["item"]["id"];
                    JObject again = Save(service, Draft("技术问题先给结论，再给步骤", field: "回答格式"));
                    Check((string)again["conflict"]["kind"] == "duplicate", "M03 identical text is a duplicate");
                    Fails(() => Save(service, Draft("导出格式使用 CSV", "project")), "invalid", "project topic is required");
                    JObject csv = Save(service, Draft("导出格式使用 CSV", "project", "灯塔", "导出格式"));
                    string csvId = (string)csv["item"]["id"];
                    JObject variant = Save(service, Draft("  导出格式使用 csv  ", "project", "灯塔", "导出格式"));
                    Check((string)variant["conflict"]["kind"] == "duplicate", "M03 case and whitespace variants dedupe");
                    JObject clash = Save(service, Draft("导出格式使用 XLSX", "project", "灯塔", "导出格式"));
                    Check((string)clash["conflict"]["kind"] == "conflict" && (string)clash["conflict"]["existing"]["id"] == csvId, "M03 same field with a new value asks to replace");
                    JObject list = service.ProcessForTest("memory.list", new JObject { ["q"] = "导出格式" }).GetAwaiter().GetResult();
                    Check(((JArray)list["items"]).Count == 1 && (string)list["items"][0]["text"] == "导出格式使用 CSV", "M03 cancel keeps the old value");
                    Fails(() => Save(service, Draft("导出格式使用 XLSX", "project", "灯塔", "导出格式"), csvId, 9), "conflict", "M07 stale version is refused");
                    Save(service, Draft("导出格式使用 XLSX", "project", "灯塔", "导出格式"), csvId, 1);
                    list = service.ProcessForTest("memory.list", new JObject { ["q"] = "导出格式" }).GetAwaiter().GetResult();
                    Check(((JArray)list["items"]).Count == 1 && (string)list["items"][0]["text"] == "导出格式使用 XLSX" && (int)list["items"][0]["version"] == 2, "M03 replace keeps the id and bumps the version");
                    Save(service, Draft("导出格式使用 PDF", "project", "奥德赛", "导出格式"));
                    JObject other = Save(service, Draft("喝咖啡", "habit", chat: true));
                    service.ProcessForTest("memory.pause", new JObject { ["id"] = (string)other["item"]["id"], ["expectedVersion"] = 1 }).GetAwaiter().GetResult();
                    Save(service, Draft("临时的笔记", "event", chat: true, field: ""));

                    // M04: project scoping, paused items and the expiry boundary.
                    List<string> choose;
                    var now = DateTime.UtcNow;
                    var items = new MemoryStore(file, b => b, b => b).Read(d => d.Items);
                    Check(MemoryContext.Recall(items, "灯塔和奥德赛的导出格式定了吗？", "", now, out choose).Count == 0 && choose?.Count == 2, "M04 two projects ask the user to choose");
                    { var loose = MemoryContext.Recall(items, "导出格式定了吗？", "", now, out choose); Check(loose.Count == 1 && loose[0].Item.Kind == "preference", "M04 project records need the full topic when no project is chosen; global preferences still apply"); }
                    var hits = MemoryContext.Recall(items, "导出格式定了吗？", "灯塔", now, out choose);
                    Check(hits.Count == 2 && hits[0].Item.Text == "导出格式使用 XLSX" && hits[0].Score == 105 && hits[1].Item.Kind == "preference", "M04 the chosen project excludes the same field elsewhere");
                    Check(!MemoryContext.Recall(items, "喝咖啡", "", now, out choose).Any(h => h.Item.Kind == "habit"), "M04 paused items never match");
                    var expiring = Save(service, Draft("明天到期的事项", "event"));
                    DateTime expiry = (DateTime)expiring["item"]["expiresUtc"];
                    items = new MemoryStore(file, b => b, b => b).Read(d => d.Items);
                    Check(!items.First(i => (string)expiring["item"]["id"] == i.Id.ToString()).Usable(expiry), "M04 a record expiring exactly now is excluded");

                    // M05: stable ordering, at most four records and the 1,200 unit budget.
                    for (int i = 0; i < 10; i++) Save(service, Draft("灯塔报表第 " + i + " 版 🙂 需要复核", "project", "灯塔", "备注" + i));
                    items = new MemoryStore(file, b => b, b => b).Read(d => d.Items);
                    hits = MemoryContext.Recall(items, "灯塔", "", now, out choose);
                    var again2 = MemoryContext.Recall(items, "灯塔", "", now, out choose);
                    Check(hits.Count == 4 && hits.Select(h => h.Item.Id).SequenceEqual(again2.Select(h => h.Item.Id)), "M05 at most four hits in a stable order");
                    JArray outgoing = MemoryContext.Apply(new JArray(new JObject { ["role"] = "system", ["content"] = "你是旺仔。" }, new JObject { ["role"] = "user", ["content"] = "灯塔？" }), hits);
                    string reference = (string)outgoing[outgoing.Count - 1]["content"];
                    Check(reference.Length - "灯塔？".Length <= MemoryContext.Budget + 200 && reference.Contains("参考资料"), "M05 the reference block stays within budget");
                    Check(!reference.Contains("\"id\"") && !reference.Contains("tags") && !reference.Contains("source"), "M05 identifiers and metadata never travel");
                    Check((string)outgoing[0]["content"] == MemoryContext.Instruction, "M05 the fixed instruction precedes the request");

                    // M06/M07: preview tokens are single use and bound to page, revision, selection and history.
                    var messages = new JArray(new JObject { ["role"] = "system", ["content"] = "你是旺仔。" }, new JObject { ["role"] = "user", ["content"] = "灯塔的导出格式？" });
                    JObject preview = service.ProcessForTest("memory.preview", new JObject { ["question"] = "灯塔的导出格式？", ["project"] = "灯塔", ["messages"] = messages, ["configVersion"] = 0 }).GetAwaiter().GetResult();
                    string token = (string)preview["token"];
                    Check(token != null && ((JArray)preview["items"]).Count >= 1 && ((JArray)preview["items"]).Count <= 4 && (string)preview["items"][0]["text"] == "导出格式使用 XLSX", "M06 preview lists the project hit first");
                    var context = new JObject { ["v"] = 1, ["previewToken"] = token, ["selected"] = new JArray(new JObject { ["id"] = csvId, ["version"] = 2 }) };
                    JArray enhanced = service.Apply(context, messages, "r1");
                    Check(enhanced.Count == 3 && ((string)enhanced[2]["content"]).Contains("导出格式使用 XLSX"), "M06 only the confirmed text is attached");
                    Fails(() => service.Apply(context, messages, "r2"), "stalePreview", "M07 tokens are consumed once");
                    Func<JObject> fresh = () => service.ProcessForTest("memory.preview", new JObject { ["question"] = "灯塔的导出格式？", ["project"] = "灯塔", ["messages"] = messages, ["configVersion"] = 0 }).GetAwaiter().GetResult();
                    string wrong = (string)fresh()["token"];
                    Fails(() => service.Apply(new JObject { ["v"] = 1, ["previewToken"] = wrong, ["selected"] = new JArray(new JObject { ["id"] = csvId, ["version"] = 1 }) }, messages, "r"), "stalePreview", "M07 a wrong version is refused");
                    string changed = (string)fresh()["token"];
                    Fails(() => service.Apply(new JObject { ["v"] = 1, ["previewToken"] = changed, ["selected"] = new JArray(new JObject { ["id"] = csvId, ["version"] = 2 }) }, new JArray(new JObject { ["role"] = "user", ["content"] = "改过的问题" }), "r"), "stalePreview", "M07 a changed question is refused");
                    JObject second = fresh();
                    Save(service, Draft("导出格式使用 Parquet", "project", "灯塔", "导出格式"), csvId, 2);
                    Fails(() => service.Apply(new JObject { ["v"] = 1, ["previewToken"] = (string)second["token"], ["selected"] = new JArray(second["items"].Select(i => new JObject { ["id"] = i["id"], ["version"] = i["version"] })) }, messages, "r"), "stalePreview", "M07 editing a record invalidates its preview");
                    config = 1;
                    Fails(() => service.ProcessForTest("memory.preview", new JObject { ["question"] = "q", ["messages"] = messages, ["configVersion"] = 0 }).GetAwaiter().GetResult(), "stalePreview", "M07 a changed model configuration invalidates previews");

                    // M11: follow-up authorizations only expose identifiers and end exactly once.
                    JObject follow = Save(service, new JObject { ["text"] = "周五下午有面试", ["kind"] = "event", ["source"] = "manual", ["allowChat"] = false,
                        ["followUp"] = new JObject { ["fromUtc"] = DateTime.UtcNow.AddMinutes(-5).ToString("o"), ["untilUtc"] = DateTime.UtcNow.AddHours(3).ToString("o") } });
                    string followItem = (string)follow["item"]["id"];
                    var due = service.ListDue(DateTime.UtcNow);
                    Check(due.Count == 1 && due[0].ItemVersion == 1, "M11 a pending authorization inside its window is due");
                    Check(!service.IsEligible(due[0].FollowUpId, 2, DateTime.UtcNow) && !service.IsEligible(due[0].FollowUpId, 1, due[0].UntilUtc), "M11 the window end is exclusive and versions must match");
                    var invalidated = new List<Guid>();
                    service.Invalidated += ids => invalidated.AddRange(ids);
                    service.ProcessForTest("memory.delete", new JObject { ["id"] = followItem, ["expectedVersion"] = 1 }).GetAwaiter().GetResult();
                    Check(!service.IsEligible(due[0].FollowUpId, 1, DateTime.UtcNow) && invalidated.Contains(due[0].FollowUpId), "M11 deleting the record revokes its follow-up");
                    Check(service.ListDue(DateTime.UtcNow).Count == 0, "M11 a revoked follow-up is no longer due");

                    // M08: extracted candidates are validated against the quoted source.
                    string reply = "[{\"kind\":\"project\",\"topic\":\"灯塔\",\"field\":\"导出格式\",\"text\":\"导出格式使用 XLSX\",\"sourceIndex\":0,\"quote\":\"导出格式使用 XLSX\"}," +
                        "{\"kind\":\"project\",\"text\":\"捏造的内容\",\"sourceIndex\":0,\"quote\":\"不存在的原句\"}," +
                        "{\"kind\":\"profile\",\"text\":\"密码：abcd1234\",\"sourceIndex\":1,\"quote\":\"密码：abcd1234\"}," +
                        "{\"kind\":\"profile\",\"text\":\"越界\",\"sourceIndex\":5,\"quote\":\"x\"}]";
                    string asked = null;
                    var extractor = new MemoryService(post, new MemoryStore(Path.Combine(dir, "extract-" + Guid.NewGuid().ToString("N") + ".dat"), b => b, b => b),
                        () => 0, n => "http://local", messages2 => { asked = messages2.ToString(); return Task.FromResult(reply); }, null, null);
                    extractor.Ready("page-2");
                    extractor.ProcessForTest("memory.settings", new JObject { ["enabled"] = true }).GetAwaiter().GetResult();
                    JObject extracted = extractor.ProcessForTest("memory.extract", new JObject { ["configVersion"] = 0,
                        ["messages"] = new JArray(new JObject { ["content"] = "导出格式使用 XLSX" }, new JObject { ["content"] = "密码：abcd1234" }) }).GetAwaiter().GetResult();
                    Check(((JArray)extracted["candidates"]).Count == 1 && (int)extracted["rejected"] == 3, "M08 fabricated, secret and out-of-range candidates are rejected");
                    Fails(() => extractor.ProcessForTest("memory.extract", new JObject { ["configVersion"] = 0, ["messages"] = new JArray(new JObject { ["content"] = "token: abcdefgh12345" }) }).GetAwaiter().GetResult(), "invalid", "M08 a request made only of secret sources is refused");
                    Check(asked != null && !asked.Contains("abcd1234"), "M08 secret-looking sources are never sent to the model");
                    JObject plain = extractor.ProcessForTest("memory.preview", new JObject { ["question"] = "你好", ["messages"] = messages, ["configVersion"] = 0 }).GetAwaiter().GetResult();
                    Check(plain["token"] == null && ((JArray)plain["items"]).Count == 0, "M06 no hit means no token and a plain request");

                    // M10/M12: a damaged file is preserved, never replaced by an empty store; clearing rotates the store id.
                    Guid storeId = new MemoryStore(file, b => b, b => b).Read(d => d.StoreId);
                    Fails(() => service.ProcessForTest("memory.clear", new JObject { ["token"] = "wrong", ["expectedRevision"] = 1 }).GetAwaiter().GetResult(), "stalePreview", "M12 clearing needs the single-use token");
                    JObject prepared = service.ProcessForTest("memory.prepareClear", new JObject()).GetAwaiter().GetResult();
                    long revision = new MemoryStore(file, b => b, b => b).Read(d => d.Revision);
                    JObject cleared = service.ProcessForTest("memory.clear", new JObject { ["token"] = prepared["token"], ["expectedRevision"] = revision }).GetAwaiter().GetResult();
                    Check((int)cleared["count"] == 0 && (long)cleared["revision"] > revision && new MemoryStore(file, b => b, b => b).Read(d => d.StoreId) != storeId, "M12 clearing rotates the store id");
                    string raw = File.ReadAllText(file, Encoding.UTF8);
                    Check(!raw.Contains("面试") && !raw.Contains("导出格式"), "M12 deleted text leaves no copy in the store");
                }
                File.WriteAllText(file, "not a store");
                var broken = new MemoryStore(file, b => b, b => b);
                Check(!broken.Load() && broken.Unreadable && File.ReadAllText(file) == "not a store", "M10 a damaged file is kept untouched");
                Fails(() => broken.Transact(d => { d.Enabled = true; return true; }), "unavailable", "M10 writes stop while the file is unreadable");
                string blocked = Path.Combine(dir, "blocked");
                File.WriteAllText(blocked, "file");
                var unwritable = new MemoryStore(Path.Combine(blocked, MemoryStore.FileName), b => b, b => b);
                Fails(() => unwritable.Transact(d => { d.Enabled = true; return true; }), "unavailable", "M10 a failed write never reports success");
                broken.Reset();
                Check(!broken.Unreadable && !File.Exists(file), "M10 an explicit reset is the only way past a damaged file");
                Console.WriteLine("PASS: memory store, dedupe, recall, previews, follow-ups, extraction and recovery (" + passed + " checks)");
                return 0;
            }
            catch (Exception e) { Console.Error.WriteLine(e); return 1; }
            finally { try { Directory.Delete(dir, true); } catch (IOException) { } }
        }
    }
}

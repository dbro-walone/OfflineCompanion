using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Newtonsoft.Json;
using Newtonsoft.Json.Linq;

namespace Wangzai.Office
{
    // Serializes page mutations. Long-running model calls do not own the writer queue.
    internal sealed class MemoryService : IFollowUpSource, IDisposable
    {
        private const int PageSize = 30, MaxExtractMessages = 6, MaxExtractUnits = 6000, MaxCandidates = 5;
        private const string ExtractInstruction =
            "从用户自己的消息中提取值得长期记住的明确事实。只提取用户明确陈述的内容，保留否定和时态，不推断身份、健康或情绪，不补充用户没有说出的信息。" +
            "每条附上原句标注的序号 sourceIndex（从 0 开始）和逐字引用 quote。只输出 JSON 数组，不要解释或代码围栏，最多 5 项，没有可提取内容时输出 []。" +
            "格式：[{\"kind\":\"profile|preference|project|event|habit\",\"topic\":\"主题或项目，可空\",\"field\":\"单一事实，可空\",\"text\":\"记住的内容\",\"sourceIndex\":0,\"quote\":\"原句片段\"}]";
        private sealed class Preview
        {
            public string Page, Question, Hash, Token;
            public int ConfigVersion;
            public long Revision;
            public Guid StoreId;
            public DateTime Expires;
            public List<MemoryHit> Hits = new List<MemoryHit>();
        }
        private static readonly string[] Writes = { "memory.settings", "memory.save", "memory.pause", "memory.resume", "memory.delete", "memory.clear", "memory.reset" };

        private readonly MemoryStore store;
        private readonly Action<JObject> post;
        private readonly Func<int> configVersion;
        private readonly Func<string, string> endpoint;
        private readonly Func<JArray, int, Task<string>> ask;
        private readonly Func<Guid, Guid, bool> openDetail;
        private readonly Action<HashSet<string>> revoke;
        private readonly SemaphoreSlim queue = new SemaphoreSlim(1, 1);
        private readonly object gate = new object();
        private readonly Dictionary<string, Preview> previews = new Dictionary<string, Preview>();
        private readonly Dictionary<string, JObject> replies = new Dictionary<string, JObject>();
        private readonly Dictionary<string, HashSet<Guid>> inflight = new Dictionary<string, HashSet<Guid>>();
        private readonly Queue<string> replyOrder = new Queue<string>();
        private string clearToken;
        private DateTime clearExpires;
        private string page = "";
        private volatile bool closed;
        public event Action<IReadOnlyList<Guid>> Invalidated;

        public MemoryService(Action<JObject> post, MemoryStore store, Func<int> configVersion, Func<string, string> endpoint,
            Func<JArray, int, Task<string>> ask, Func<Guid, Guid, bool> openDetail, Action<HashSet<string>> revoke)
        {
            this.post = post; this.store = store; this.configVersion = configVersion; this.endpoint = endpoint;
            this.ask = ask; this.openDetail = openDetail; this.revoke = revoke;
            store.Load();
            Run(() => ExpireNow());
        }

        public bool Available { get { return !store.Unreadable; } }
        public bool Enabled { get { try { return store.Read(d => d.Enabled); } catch (MemoryException) { return false; } } }

        // Each ready starts a new page generation: old previews, replies and tokens die with it.
        public void Ready(string pageId)
        {
            lock (gate)
            {
                page = pageId ?? "";
                previews.Clear(); replies.Clear(); replyOrder.Clear(); inflight.Clear();
                clearToken = null;
            }
        }

        public void ConfigurationChanged()
        {
            lock (gate) previews.Clear();
        }

        public void Dispose() { closed = true; }

        private void Run(Func<Task> work)
        {
            if (closed) return;
            Task.Run(async () => {
                try
                {
                    await queue.WaitAsync();
                    try { if (!closed) await work(); }
                    finally { queue.Release(); }
                }
                catch (Exception) { }
            });
        }

        private void Run(Action work) { Run(() => { work(); return Task.FromResult(true); }); }

        private JObject Result(string id, bool ok, JObject data, MemoryException error)
        {
            var result = new JObject { ["type"] = "memory.result", ["requestId"] = id, ["ok"] = ok };
            try { result["revision"] = store.Read(d => d.Revision); } catch (MemoryException) { result["revision"] = 0; }
            if (ok) result["data"] = data ?? new JObject();
            else result["error"] = new JObject { ["code"] = error.Code, ["text"] = error.Message };
            return result;
        }

        private void Changed(bool all, params Guid[] ids)
        {
            var message = new JObject { ["type"] = "memory.changed", ["revision"] = 0 };
            try { message["revision"] = store.Read(d => d.Revision); } catch (MemoryException) { }
            if (all) message["all"] = true;
            else message["ids"] = new JArray(ids.Distinct().Select(g => (JToken)g.ToString("D")));
            post(message);
        }

        private void Invalidate(IEnumerable<Guid> followUps)
        {
            var ids = followUps.Distinct().ToList();
            if (ids.Count == 0) return;
            lock (gate)
            {
                foreach (string token in previews.Where(p => p.Value.Hits.Any(h => ids.Contains(h.Item.FollowUp?.Id ?? Guid.Empty))).Select(p => p.Key).ToList())
                    previews.Remove(token);
            }
            Invalidated?.Invoke(ids);
        }

        private void Revoke(HashSet<Guid> ids)
        {
            if (ids.Count == 0) return;
            lock (gate)
            {
                foreach (string token in previews.Where(p => p.Value.Hits.Any(h => ids.Contains(h.Item.Id))).Select(p => p.Key).ToList())
                    previews.Remove(token);
                var running = inflight.Where(pair => pair.Value.Overlaps(ids)).Select(pair => pair.Key).ToList();
                if (running.Count > 0) revoke?.Invoke(new HashSet<string>(running));
            }
        }

        public void Handle(JObject request)
        {
            if (closed || request == null) return;
            string type = request.Value<string>("type"), id = request["requestId"]?.ToString();
            string generation = page;
            bool write = Writes.Contains(type);
            // Never hold the mutation queue while waiting for a remote completion.
            Func<Task> dispatch = async () => {
                if (closed || generation != page) return;
                JObject response;
                lock (gate)
                {
                    if (write && id != null && replies.TryGetValue(id, out response))
                    {
                        JObject again = response;
                        Task.Run(() => post(again));
                        return;
                    }
                }
                try { response = Result(id, true, await Process(type, request), null); }
                catch (MemoryException e) { response = Result(id, false, null, e); }
                catch (Exception) { response = Result(id, false, null, new MemoryException("unavailable", "本机记忆操作失败，请稍后重试。")); }
                if (closed || generation != page) return;
                if (write && id != null)
                {
                    lock (gate)
                    {
                        replies[id] = response; replyOrder.Enqueue(id);
                        while (replyOrder.Count > 64) replies.Remove(replyOrder.Dequeue());
                    }
                }
                post(response);
            };
            if (type == "memory.extract") Task.Run(dispatch);
            else Run(dispatch);
        }

        internal Task<JObject> ProcessForTest(string type, JObject request) { return Process(type, request); }

        private async Task<JObject> Process(string type, JObject request)
        {
            DateTime now = DateTime.UtcNow;
            switch (type)
            {
                case "memory.settings":
                    if (request["enabled"]?.Type == JTokenType.Boolean)
                    {
                        bool enable = (bool)request["enabled"];
                        List<Guid> cancelled = null;
                        long revision = store.Transact(work => {
                            if (request["expectedRevision"]?.Type == JTokenType.Integer && (long)request["expectedRevision"] != work.Revision - 1)
                                throw new MemoryException("conflict", "记忆设置已变化，请重新打开后再试。");
                            work.Enabled = enable;
                            cancelled = new List<Guid>();
                            if (!enable)
                                foreach (var item in work.Items.Where(i => i.FollowUp?.Status == "pending"))
                                {
                                    cancelled.Add(item.FollowUp.Id);
                                    item.FollowUp.Status = "cancelled";
                                    item.Version++;
                                    item.UpdatedUtc = now;
                                }
                            return work.Revision;
                        });
                        if (!enable)
                        {
                            Invalidate(cancelled);
                            RevokeAll();
                            Changed(true);
                        }
                        return Settings(revision);
                    }
                    goto case "memory.retry";
                case "memory.retry":
                    store.Load();
                    return store.Unreadable ? new JObject { ["available"] = false, ["enabled"] = false } : Settings();
                case "memory.reset":
                    if (request["confirm"]?.Type != JTokenType.Boolean || !(bool)request["confirm"])
                        throw new MemoryException("invalid", "重置需要明确确认。");
                    store.Reset();
                    RevokeAll();
                    Changed(true);
                    return Settings(0);
                case "memory.list":
                    return store.ReadFresh(work => {
                        string q = MemoryRules.Norm(request["q"]?.ToString()), kind = request["kind"]?.ToString() ?? "", topic = request["topic"]?.ToString() ?? "";
                        string purpose = request["purpose"]?.ToString() ?? "";
                        var all = work.Items.Where(i => (kind.Length == 0 || i.Kind == kind) && (topic.Length == 0 || i.Topic == topic) &&
                            (purpose != "chat" || work.Enabled && i.AllowChat && i.Usable(now)) && (purpose != "followUp" || i.FollowUp != null && i.FollowUp.Status == "pending") &&
                            (q.Length == 0 || MemoryRules.Norm(i.Text + " " + i.Topic + " " + i.Field + " " + string.Join(" ", i.Tags)).Contains(q)))
                            .OrderByDescending(i => i.UpdatedUtc).ThenBy(i => i.Id).ToList();
                        int cursor = request["cursor"]?.Type == JTokenType.Integer ? (int)request["cursor"] : 0;
                        var pageOf = all.Skip(cursor).Take(purpose == "chat" ? MemoryRules.MaxItems : PageSize).ToList();
                        return new JObject {
                            ["items"] = new JArray(pageOf.Select(i => i.ToJson())), ["total"] = all.Count,
                            ["next"] = cursor + pageOf.Count < all.Count ? (JToken)(cursor + pageOf.Count) : JValue.CreateNull()
                        };
                    });
                case "memory.get":
                    return store.ReadFresh(work => {
                        var item = Find(work, ParseId(request["id"]) ?? Guid.Empty);
                        if (request["visit"] != null && (!work.Enabled || !item.Usable(now) || item.FollowUp?.Status != "done" ||
                            item.FollowUp.Id != ParseId(request["visit"]) || now < item.FollowUp.FromUtc || now >= item.FollowUp.UntilUtc))
                            throw new MemoryException("invalid", "这次回访已失效。");
                        return new JObject { ["item"] = item.ToJson() };
                    });
                case "memory.save":
                {
                    var draft = request["draft"] as JObject;
                    if (draft == null) throw new MemoryException("invalid", "缺少记忆内容。");
                    Guid? id = ParseId(request["id"]);
                    HashSet<Guid> touched = new HashSet<Guid>();
                    List<Guid> cancelled = new List<Guid>();
                    var outcome = store.Transact(work => {
                        RequireEnabled(work);
                        MemoryItem existing = id == null ? null : Find(work, id.Value);
                        if (existing != null && request["expectedVersion"]?.Type != JTokenType.Integer)
                            throw new MemoryException("invalid", "修改记忆需要带上当前版本。");
                        if (existing != null && (int)request["expectedVersion"] != existing.Version)
                            throw new MemoryException("conflict", "这条记忆已被修改，请重新打开后对比。");
                        MemoryItem item = MemoryRules.Draft(draft, existing, now);
                        Func<MemoryItem, bool> sameKey = other => other.Id != item.Id && other.Kind == item.Kind &&
                            MemoryRules.Norm(other.Topic) == MemoryRules.Norm(item.Topic) && MemoryRules.Norm(other.Field) == MemoryRules.Norm(item.Field);
                        MemoryItem twin = work.Items.FirstOrDefault(other => sameKey(other) && MemoryRules.Norm(other.Text) == MemoryRules.Norm(item.Text));
                        MemoryItem clash = item.Field.Length == 0 ? null : work.Items.FirstOrDefault(other => sameKey(other) && MemoryRules.Norm(other.Text) != MemoryRules.Norm(item.Text));
                        MemoryItem rival = twin ?? clash;
                        if (rival != null)
                            return new JObject { ["conflict"] = new JObject { ["kind"] = twin != null ? "duplicate" : "conflict", ["existing"] = rival.ToJson() } };
                        if (existing == null) work.Items.Add(item);
                        else
                        {
                            if (existing.FollowUp != null && existing.FollowUp.Id != (item.FollowUp?.Id ?? Guid.Empty)) cancelled.Add(existing.FollowUp.Id);
                            work.Items[work.Items.IndexOf(existing)] = item;
                        }
                        touched.Add(item.Id);
                        return new JObject { ["item"] = item.ToJson() };
                    });
                    if (outcome["conflict"] == null)
                    {
                        Invalidate(cancelled);
                        Revoke(touched);
                        Changed(false, touched.ToArray());
                    }
                    return outcome;
                }
                case "memory.pause":
                case "memory.resume":
                case "memory.delete":
                {
                    Guid target = ParseId(request["id"]) ?? throw new MemoryException("invalid", "缺少记忆编号。");
                    List<Guid> cancelled = new List<Guid>();
                    string state = null;
                    long revision = store.Transact(work => {
                        MemoryItem item = Find(work, target);
                        if (request["expectedVersion"]?.Type == JTokenType.Integer && (int)request["expectedVersion"] != item.Version)
                            throw new MemoryException("conflict", "这条记忆已被修改，请刷新后重试。");
                        if (type == "memory.delete")
                        {
                            if (item.FollowUp != null && item.FollowUp.Status == "pending") cancelled.Add(item.FollowUp.Id);
                            work.Items.Remove(item);
                        }
                        else
                        {
                            item = Json.Clone(item);
                            work.Items[work.Items.IndexOf(work.Items.First(i => i.Id == target))] = item;
                            item.Version++;
                            item.UpdatedUtc = now;
                            item.State = type == "memory.pause" ? "paused" : "active";
                            if (item.State == "paused" && item.FollowUp != null && item.FollowUp.Status == "pending")
                            { item.FollowUp.Status = "cancelled"; cancelled.Add(item.FollowUp.Id); }
                            state = item.State;
                        }
                        return work.Revision;
                    });
                    Invalidate(cancelled);
                    Revoke(new HashSet<Guid> { target });
                    Changed(false, target);
                    return new JObject { ["id"] = target.ToString("D"), ["state"] = state, ["revision"] = revision };
                }
                case "memory.prepareClear":
                    return store.Read(work => {
                        clearToken = Token(); clearExpires = now.AddSeconds(60);
                        return new JObject { ["count"] = work.Items.Count, ["token"] = clearToken, ["expiresIn"] = 60 };
                    });
                case "memory.clear":
                {
                    if (clearToken == null || (string)request["token"] != clearToken || now > clearExpires)
                        throw new MemoryException("stalePreview", "确认已过期，请重新发起清空。");
                    if (request["expectedRevision"]?.Type != JTokenType.Integer)
                        throw new MemoryException("invalid", "缺少库版本。");
                    clearToken = null;
                    List<Guid> cancelled = new List<Guid>();
                    long revision = store.Transact(work => {
                        if ((long)request["expectedRevision"] != work.Revision - 1) throw new MemoryException("conflict", "记忆已变化，请重新确认清空。");
                        cancelled = work.Items.Where(i => i.FollowUp != null && i.FollowUp.Status == "pending").Select(i => i.FollowUp.Id).ToList();
                        work.Items = new List<MemoryItem>();
                        work.StoreId = Guid.NewGuid();
                        return work.Revision;
                    });
                    Invalidate(cancelled);
                    RevokeAll();
                    Changed(true);
                    return new JObject { ["revision"] = revision, ["count"] = 0 };
                }
                case "memory.extract":
                    return await Extract(request);
                case "memory.preview":
                    return PreviewFor(request, now);
                default:
                    throw new MemoryException("invalid", "未知的记忆操作。");
            }
        }

        private void RevokeAll()
        {
            HashSet<string> requests;
            lock (gate)
            {
                requests = new HashSet<string>(inflight.Keys) { "memory-extract" };
                previews.Clear();
                inflight.Clear();
            }
            revoke?.Invoke(requests);
        }

        private static void RequireEnabled(MemoryData work)
        {
            if (!work.Enabled) throw new MemoryException("disabled", "本机记忆已关闭。");
        }

        private JObject Settings(long? revision = null)
        {
            return store.Read(work => new JObject { ["available"] = true, ["enabled"] = work.Enabled, ["revision"] = revision ?? work.Revision });
        }

        private static Guid? ParseId(JToken value)
        {
            Guid id;
            if (value == null || value.Type == JTokenType.Null) return null;
            if (value.Type != JTokenType.String || !Guid.TryParseExact((string)value, "D", out id)) throw new MemoryException("invalid", "记忆编号无效。");
            return id;
        }

        private static MemoryItem Find(MemoryData work, Guid id)
        {
            MemoryItem item = work.Items.FirstOrDefault(i => i.Id == id);
            if (item == null) throw new MemoryException("invalid", "这条记忆已不存在，请刷新列表。");
            return item;
        }

        private static string Token()
        {
            byte[] random = new byte[24];
            using (var rng = RandomNumberGenerator.Create()) rng.GetBytes(random);
            return Convert.ToBase64String(random);
        }

        private async Task<JObject> Extract(JObject request)
        {
            var lines = request["messages"] as JArray;
            if (lines == null || lines.Count < 1 || lines.Count > MaxExtractMessages) throw new MemoryException("invalid", "请选择 1 到 " + MaxExtractMessages + " 条自己的消息。");
            var numbered = new StringBuilder();
            var sources = new Dictionary<int, string>();
            int units = 0;
            for (int i = 0; i < lines.Count; i++)
            {
                string content = lines[i]?["content"]?.ToString();
                if (content == null || (units += content.Length) > MaxExtractUnits) throw new MemoryException("invalid", "选中的原文合计超过 " + MaxExtractUnits + " 个字符，请缩小选择。");
                // A message that looks like a credential is never sent to the model; the others still can be.
                if (string.IsNullOrWhiteSpace(content) || MemoryRules.LooksSecret(content)) continue;
                sources[i] = content;
                numbered.Append(i).Append(". ").Append(content.Replace("\r", " ").Replace("\n", " ")).Append('\n');
            }
            if (sources.Count == 0) throw new MemoryException("invalid", "选中的原文看起来包含口令或密钥，请先删去敏感片段。");
            int version = request["configVersion"]?.Type == JTokenType.Integer ? (int)request["configVersion"] : -1;
            var messages = new JArray(new JObject { ["role"] = "system", ["content"] = ExtractInstruction },
                new JObject { ["role"] = "user", ["content"] = numbered.ToString() });
            string answer;
            MemoryData snapshot = null;
            try
            {
                // Register the cancellable operation before permitting a concurrent disable.
                var response = store.ReadFresh(work => {
                    RequireEnabled(work);
                    if (version != configVersion()) throw new MemoryException("stalePreview", "模型配置已变化，请重新提取。");
                    snapshot = work;
                    return ask(messages, version);
                });
                answer = await response;
            }
            catch (MemoryException) { throw; }
            catch (OperationCanceledException) { throw new MemoryException("cancelled", "已取消提取。"); }
            catch (Notice e) { throw new MemoryException("unavailable", e.Message); }
            catch (Exception) { throw new MemoryException("unavailable", "提取失败，请检查模型配置后重试，或改为手动保存。"); }
            if (version != configVersion() || !store.ReadFresh(d => d.Enabled && d.StoreId == snapshot.StoreId && d.Revision == snapshot.Revision))
                throw new MemoryException("stalePreview", "模型或记忆库已变化，请重新提取。");
            var candidates = new JArray();
            int rejected = 0;
            JArray parsed;
            try
            {
                parsed = JToken.Parse(answer) as JArray;
            }
            catch (JsonException) { return new JObject { ["candidates"] = candidates, ["rejected"] = -1 }; }
            if (parsed == null || parsed.Count > MaxCandidates) return new JObject { ["candidates"] = candidates, ["rejected"] = -1 };
            foreach (JToken entry in parsed)
            {
                try
                {
                    var row = entry as JObject;
                    int index = row?["sourceIndex"]?.Type == JTokenType.Integer ? (int)row["sourceIndex"] : -1;
                    string quote = row?["quote"]?.ToString(), text = row?["text"]?.ToString();
                    string source;
                    if (index < 0 || !sources.TryGetValue(index, out source) || string.IsNullOrEmpty(quote) || !source.Contains(quote) ||
                        string.IsNullOrEmpty(text) || !MemoryRules.Kinds.Contains(row["kind"]?.ToString()) || MemoryRules.LooksSecret(text))
                    { rejected++; continue; }
                    var draft = new JObject { ["kind"] = row["kind"], ["topic"] = row["topic"], ["field"] = row["field"], ["text"] = text, ["source"] = "extracted" };
                    MemoryItem item = MemoryRules.Draft(draft, null, DateTime.UtcNow);
                    candidates.Add(new JObject { ["item"] = item.ToJson(), ["sourceIndex"] = index, ["quote"] = quote.Substring(0, Math.Min(120, quote.Length)) });
                }
                catch (MemoryException) { rejected++; }
            }
            return new JObject { ["candidates"] = candidates, ["rejected"] = rejected };
        }

        private JObject PreviewFor(JObject request, DateTime now)
        {
            string question = request["question"]?.ToString() ?? "";
            JArray messages = request["messages"] as JArray;
            if (messages == null || messages.Count == 0) throw new MemoryException("invalid", "缺少对话内容。");
            int version = request["configVersion"]?.Type == JTokenType.Integer ? (int)request["configVersion"] : -1;
            if (version != configVersion()) throw new MemoryException("stalePreview", "模型配置已变化，请重新预览。");
            var manual = request["manual"] as JArray;
            var picks = new HashSet<Guid>();
            if (manual != null) foreach (JToken id in manual) picks.Add(ParseId(id) ?? Guid.Empty);
            return store.ReadFresh(work => {
                RequireEnabled(work);
                List<string> choose = null;
                List<MemoryHit> hits = manual == null
                    ? MemoryContext.Recall(work.Items, question, request["project"]?.ToString() ?? "", now, out choose)
                    : MemoryContext.Limit(work.Items.Where(i => picks.Contains(i.Id) && i.AllowChat && i.Usable(now))
                        .OrderByDescending(i => i.UpdatedUtc).ThenBy(i => i.Id)
                        .Select(i => new MemoryHit { Item = i, Score = 0, Reason = "手动选择" }));
                if (manual != null && hits.Count != picks.Count)
                    throw new MemoryException("invalid", "所选记忆已失效或超出限制。请选择最多 4 条、最多一条偏好，合计不超过 1,200 字符。");
                if (choose != null) return new JObject { ["items"] = new JArray(), ["chooseProject"] = new JArray(choose) };
                var data = new JObject { ["items"] = new JArray(), ["configVersion"] = version, ["budget"] = MemoryContext.Budget };
                if (hits.Count == 0) return data;
                var preview = new Preview { Page = page, Question = question, Hash = MemoryContext.Fingerprint(messages), ConfigVersion = version,
                    Revision = work.Revision, StoreId = work.StoreId, Expires = now.AddSeconds(60), Hits = hits };
                preview.Token = Token();
                lock (gate)
                {
                    previews[preview.Token] = preview;
                    foreach (string stale in previews.Where(p => p.Value.Expires <= now).Select(p => p.Key).ToList()) previews.Remove(stale);
                    while (previews.Count > 8) previews.Remove(previews.Keys.First());
                }
                data["token"] = preview.Token;
                data["expiresUtc"] = preview.Expires;
                data["model"] = new JObject { ["base"] = endpoint("base"), ["model"] = endpoint("model") };
                data["items"] = new JArray(hits.Select(h => new JObject { ["id"] = h.Item.Id.ToString("D"), ["version"] = h.Item.Version, ["topic"] = h.Item.Topic,
                    ["field"] = h.Item.Field, ["text"] = h.Item.Text, ["reason"] = h.Reason, ["score"] = h.Score }));
                return data;
            });
        }

        // Called by the model bridge on the window thread after a page-supplied preview token.
        public JArray Apply(JObject context, JArray messages, string requestId)
        {
            if (context == null || context.Value<int?>("v") != 1) throw new MemoryException("invalid", "记忆引用格式无效。");
            Preview preview;
            lock (gate)
            {
                string token = context.Value<string>("previewToken");
                if (token == null || !previews.TryGetValue(token, out preview) || preview.Page != page || preview.Expires <= DateTime.UtcNow)
                    throw new MemoryException("stalePreview", "记忆预览已失效，请重新预览后再发送。");
                previews.Remove(token);
            }
            if (preview.ConfigVersion != configVersion())
                throw new MemoryException("stalePreview", "模型配置已变化，请重新预览。");
            var selected = context["selected"] as JArray;
            if (selected == null || selected.Count == 0 || selected.Count > MemoryContext.MaxItems)
                throw new MemoryException("invalid", "请选择有效的记忆。");
            var chosen = new List<MemoryHit>();
            foreach (JToken pick in selected)
            {
                Guid id = ParseId(pick?["id"]) ?? Guid.Empty;
                int version = pick?["version"]?.Type == JTokenType.Integer ? (int)pick["version"] : -1;
                MemoryHit hit = preview.Hits.FirstOrDefault(h => h.Item.Id == id && h.Item.Version == version);
                if (hit == null || chosen.Contains(hit)) throw new MemoryException("stalePreview", "所选记忆与预览不一致，请重新预览。");
                chosen.Add(hit);
            }
            if (preview.Hash != MemoryContext.Fingerprint(messages)) throw new MemoryException("stalePreview", "对话内容已变化，请重新预览。");
            return store.ReadFresh(work => {
                if (work.StoreId != preview.StoreId || work.Revision != preview.Revision || !work.Enabled)
                    throw new MemoryException("stalePreview", "记忆库已更新，请重新预览后再发送。");
                var fresh = new List<MemoryHit>();
                foreach (MemoryHit hit in chosen)
                {
                    MemoryItem item = work.Items.FirstOrDefault(i => i.Id == hit.Item.Id);
                    if (item == null || item.Version != hit.Item.Version || !item.AllowChat || !item.Usable(DateTime.UtcNow))
                        throw new MemoryException("stalePreview", "所选记忆已失效，请重新预览后再发送。");
                    fresh.Add(new MemoryHit { Item = item, Score = hit.Score, Reason = hit.Reason });
                }
                lock (gate) inflight[requestId] = new HashSet<Guid>(fresh.Select(h => h.Item.Id));
                return MemoryContext.Apply(messages, fresh);
            });
        }

        public void Finished(string requestId)
        {
            lock (gate) inflight.Remove(requestId);
        }

        public void Expire()
        {
            if (!closed) Run(() => ExpireNow());
        }

        internal void ExpireNow()
        {
            try
            {
                var expired = new HashSet<Guid>();
                var cancelled = new List<Guid>();
                // Nothing to remove means no write: an untouched or disabled store never creates a file.
                if (!store.Read(work => work.Items.Any(i => i.Expired(DateTime.UtcNow)))) return;
                store.Transact(work => {
                    foreach (MemoryItem item in work.Items.Where(i => i.Expired(DateTime.UtcNow)).ToList())
                    {
                        expired.Add(item.Id);
                        if (item.FollowUp != null && item.FollowUp.Status == "pending") cancelled.Add(item.FollowUp.Id);
                        work.Items.Remove(item);
                    }
                    return work.Revision;
                });
                if (expired.Count > 0) { Invalidate(cancelled); Revoke(expired); Changed(false, expired.ToArray()); }
            }
            catch (MemoryException) { }
        }

        public IList<FollowUp> ListDue(DateTime nowUtc)
        {
            try
            {
                return store.Read(work => work.Items.Where(i => i.FollowUp != null && i.FollowUp.Status == "pending" && work.Enabled && i.Usable(nowUtc) &&
                        i.FollowUp.FromUtc <= nowUtc && nowUtc < i.FollowUp.UntilUtc)
                    .Select(i => new FollowUp { FollowUpId = i.FollowUp.Id, ItemVersion = i.Version, FromUtc = i.FollowUp.FromUtc, UntilUtc = i.FollowUp.UntilUtc })
                    .OrderBy(f => f.UntilUtc).ThenBy(f => f.FollowUpId).ToList());
            }
            catch (MemoryException) { return new FollowUp[0]; }
        }

        public bool IsEligible(Guid followUpId, int itemVersion, DateTime nowUtc)
        {
            try
            {
                return store.ReadFresh(work => work.Enabled && work.Items.Any(i => i.Usable(nowUtc) && i.FollowUp != null && i.FollowUp.Status == "pending" &&
                    i.FollowUp.Id == followUpId && i.Version == itemVersion && i.FollowUp.FromUtc <= nowUtc && nowUtc < i.FollowUp.UntilUtc));
            }
            catch (MemoryException) { return false; }
        }

        public bool OpenDetail(Guid followUpId, int itemVersion)
        {
            if (openDetail == null) return false;
            try
            {
                // Claim this exact grant in the same transaction that validates it.
                Guid id = store.Transact(work => {
                    DateTime now = DateTime.UtcNow;
                    var item = work.Items.FirstOrDefault(i => i.FollowUp?.Id == followUpId);
                    if (!work.Enabled || item == null || item.Version != itemVersion || !item.Usable(now) ||
                        item.FollowUp.Status != "pending" || item.FollowUp.FromUtc > now || now >= item.FollowUp.UntilUtc)
                        throw new MemoryException("invalid", "这次回访已失效。");
                    item.FollowUp.Status = "done";
                    item.Version++;
                    item.UpdatedUtc = now;
                    return item.Id;
                });
                Changed(false, id);
                return openDetail(id, followUpId);
            }
            catch (MemoryException) { return false; }
        }

        public void Finish(Guid followUpId, string outcome)
        {
            if (outcome != "dismissed") return; // OpenDetail consumes an opened grant.
            Run(() => {
                try
                {
                    store.Transact(work => {
                        foreach (MemoryItem item in work.Items.Where(i => i.FollowUp?.Id == followUpId).ToList())
                        {
                            if (item.FollowUp.Status != "pending") continue;
                            var copy = Json.Clone(item);
                            copy.FollowUp.Status = "cancelled";
                            copy.Version++;
                            copy.UpdatedUtc = DateTime.UtcNow;
                            work.Items[work.Items.IndexOf(item)] = copy;
                        }
                        return work.Revision;
                    });
                }
                catch (MemoryException) { }
            });
        }
    }

    internal sealed class Notice : Exception { public Notice(string message) : base(message) { } }
}

using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using Newtonsoft.Json;
using Newtonsoft.Json.Linq;

namespace Wangzai.Office
{
    internal sealed class MemoryException : Exception
    {
        public readonly string Code;
        public MemoryException(string code, string message) : base(message) { Code = code; }
    }

    internal static class Json
    {
        public static readonly JsonSerializerSettings Settings = new JsonSerializerSettings {
            DateFormatHandling = DateFormatHandling.IsoDateFormat, DateTimeZoneHandling = DateTimeZoneHandling.Utc
        };
        public static DateTime? Date(JToken value)
        {
            if (value == null || value.Type != JTokenType.String) return null;
            DateTimeOffset parsed;
            if (!DateTimeOffset.TryParse((string)value, CultureInfo.InvariantCulture, DateTimeStyles.None, out parsed))
                throw new MemoryException("invalid", "日期格式无法识别，请重新选择。");
            return parsed.UtcDateTime;
        }
        public static T Clone<T>(T value)
        {
            return JsonConvert.DeserializeObject<T>(JsonConvert.SerializeObject(value, Settings), Settings);
        }
    }

    internal sealed class MemoryFollowUp
    {
        public Guid Id;
        public DateTime FromUtc, UntilUtc;
        public string Status;
    }

    internal sealed class MemoryItem
    {
        public Guid Id;
        public int Version;
        public string Kind, Topic, Field, Text, Source, State;
        public List<string> Tags = new List<string>();
        public bool AllowChat;
        public MemoryFollowUp FollowUp;
        public DateTime CreatedUtc, UpdatedUtc;
        public DateTime? ExpiresUtc;

        public bool Expired(DateTime nowUtc) { return ExpiresUtc.HasValue && ExpiresUtc.Value <= nowUtc; }
        public bool Usable(DateTime nowUtc) { return State == "active" && !Expired(nowUtc); }
        public JObject ToJson()
        {
            var json = new JObject {
                ["id"] = Id.ToString("D"), ["version"] = Version, ["kind"] = Kind, ["topic"] = Topic, ["field"] = Field,
                ["text"] = Text, ["source"] = Source, ["state"] = State, ["allowChat"] = AllowChat, ["tags"] = new JArray(Tags),
                ["createdUtc"] = CreatedUtc, ["updatedUtc"] = UpdatedUtc,
                ["expiresUtc"] = ExpiresUtc == null ? JValue.CreateNull() : new JValue(ExpiresUtc.Value)
            };
            json["followUp"] = FollowUp == null ? JValue.CreateNull() : new JObject {
                ["id"] = FollowUp.Id.ToString("D"), ["fromUtc"] = FollowUp.FromUtc, ["untilUtc"] = FollowUp.UntilUtc, ["status"] = FollowUp.Status
            };
            return json;
        }
    }

    internal sealed class MemoryData
    {
        public int SchemaVersion = 1;
        public Guid StoreId = Guid.NewGuid();
        public long Revision;
        public bool Enabled;
        public List<MemoryItem> Items = new List<MemoryItem>();
    }

    internal static class MemoryRules
    {
        public static readonly string[] Kinds = { "profile", "preference", "project", "event", "habit" };
        public static readonly string[] Sources = { "manual", "userMessage", "assistantMessage", "extracted", "habitSuggestion" };
        public const int MaxItems = 1000, MaxBytes = 4 * 1024 * 1024, MaxText = 500, MaxKey = 48, MaxTags = 5, MaxTag = 24;
        private static readonly Regex Secret = new Regex(
            "-----BEGIN [A-Z ]*PRIVATE KEY-----|\\bsk-[A-Za-z0-9_-]{16,}|\\bAKIA[0-9A-Z]{16}\\b|\\bgh[pousr]_[A-Za-z0-9]{20,}|" +
            "\\bxox[baprs]-[A-Za-z0-9-]{10,}|(?:密码|口令|api[_ -]?key|secret|token|password|passwd|access[_ -]?key)" +
            "\\s*(?:[:：=]|是|为)\\s*[A-Za-z0-9_\\-!@#$%^&*.+/=]{6,}|" +
            "(?:验证码|校验码|动态码|verification code|security code|one[- ]time code|2fa code)[^0-9A-Za-z]{0,8}[0-9]{4,8}",
            RegexOptions.Compiled | RegexOptions.CultureInvariant | RegexOptions.IgnoreCase);

        public static string Norm(string text)
        {
            text = (text ?? "").Normalize(NormalizationForm.FormKC).Trim();
            return Regex.Replace(text, @"\s+", " ").ToUpperInvariant();
        }

        public static string Clean(string text) { return (text ?? "").Normalize(NormalizationForm.FormKC).Trim(); }

        public static bool LooksSecret(string text) { return Secret.IsMatch(text ?? ""); }

        public static DateTime? ParseDate(JToken value)
        {
            return value == null || value.Type == JTokenType.Null ? null : Json.Date(value);
        }

        public static string Limit(JToken value, int max, string label, bool required)
        {
            string text = Clean(value?.ToString());
            if (text.Length == 0 && required) throw new MemoryException("invalid", "请填写" + label + "。");
            if (text.Length > max) throw new MemoryException("invalid", label + "不能超过 " + max + " 个字符。");
            return text;
        }

        // Turns a page draft into a validated record. Nothing from the model reaches this path unreviewed.
        public static MemoryItem Draft(JObject input, MemoryItem existing, DateTime nowUtc)
        {
            string kind = Limit(input["kind"], 20, "类型", true).ToLowerInvariant();
            string source = Limit(input["source"], 24, "来源", true);
            if (!Kinds.Contains(kind)) throw new MemoryException("invalid", "记忆类型无效。");
            if (!Sources.Contains(source)) throw new MemoryException("invalid", "记忆来源无效。");
            var item = new MemoryItem {
                Id = existing?.Id ?? Guid.NewGuid(), Version = existing == null ? 1 : existing.Version + 1,
                CreatedUtc = existing?.CreatedUtc ?? nowUtc, UpdatedUtc = nowUtc, Kind = kind, Source = source,
                Topic = Limit(input["topic"], MaxKey, "主题", kind == "project"), Field = Limit(input["field"], MaxKey, "事项", false),
                State = existing?.State ?? "active", AllowChat = input["allowChat"]?.Type == JTokenType.Boolean && (bool)input["allowChat"]
            };
            if (kind == "project" && item.Topic.Length == 0) throw new MemoryException("invalid", "项目类记忆需要填写主题。");
            if (kind == "project" && item.Field.Length > MaxKey) throw new MemoryException("invalid", "事项名称过长。");
            item.Text = Limit(input["text"], MaxText, "内容", true);
            if (LooksSecret(item.Text)) throw new MemoryException("invalid", "内容看起来包含口令或密钥，请先删去敏感片段。");
            var tags = input["tags"] as JArray;
            if (tags != null)
            {
                if (tags.Count > MaxTags) throw new MemoryException("invalid", "最多添加 " + MaxTags + " 个标签。");
                foreach (JToken tag in tags) item.Tags.Add(Limit(tag, MaxTag, "标签", true));
            }
            DateTime? expires = ParseDate(input["expiresUtc"]);
            if (expires == null && kind == "event") expires = nowUtc.AddDays(30);
            if (expires != null && expires <= nowUtc) throw new MemoryException("invalid", "有效期需要晚于现在。");
            item.ExpiresUtc = expires;
            if (input["followUp"] is JObject window && window.Type == JTokenType.Object)
            {
                DateTime? from = ParseDate(window["fromUtc"]), until = ParseDate(window["untilUtc"]);
                if (from == null || until == null || until <= from || until - from > TimeSpan.FromHours(24))
                    throw new MemoryException("invalid", "回访时间需要是一个不超过 24 小时的区间。");
                if (until <= nowUtc) throw new MemoryException("invalid", "回访结束时间需要晚于现在。");
                if (expires != null && until > expires) throw new MemoryException("invalid", "回访时间不能晚于记忆的有效期。");
                // Only an explicit grant may schedule a new visit. An edit never revives a completed visit.
                if (existing != null && window.Value<bool?>("grant") != true) return item;
                item.FollowUp = new MemoryFollowUp {
                    Id = Guid.NewGuid(), FromUtc = from.Value, UntilUtc = until.Value, Status = "pending"
                };
            }
            return item;
        }

        public static void CheckStored(MemoryItem item)
        {
            if (item.Id == Guid.Empty || item.Version < 1 || string.IsNullOrEmpty(item.Text) || string.IsNullOrEmpty(item.Kind) ||
                string.IsNullOrEmpty(item.State) || item.State != "active" && item.State != "paused")
                throw new InvalidDataException("Invalid memory record");
            if (item.FollowUp != null && (item.FollowUp.Id == Guid.Empty || item.FollowUp.FromUtc >= item.FollowUp.UntilUtc))
                throw new InvalidDataException("Invalid follow-up window");
        }
    }

    // Encrypted per-user store. Every change is persisted before it becomes visible.
    internal sealed class MemoryStore
    {
        public const string FileName = "memory.v1.dat";
        private readonly object gate = new object();
        private readonly string file, mutex;
        private readonly Func<byte[], byte[]> protect, unprotect;
        private MemoryData data = new MemoryData();
        public bool Unreadable { get; private set; }
        public bool Present { get { lock (gate) return File.Exists(file); } }

        public MemoryStore(string file = null, Func<byte[], byte[]> protect = null, Func<byte[], byte[]> unprotect = null, string mutex = null)
        {
            this.file = file ?? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Wangzai", "Office", "Memory", FileName);
            this.mutex = mutex ?? @"Local\Wangzai.Office.Memory." + StableHash(this.file);
            this.protect = protect ?? (bytes => ProtectedData.Protect(bytes, null, DataProtectionScope.CurrentUser));
            this.unprotect = unprotect ?? (bytes => ProtectedData.Unprotect(bytes, null, DataProtectionScope.CurrentUser));
            try
            {
                string folder = Path.GetDirectoryName(this.file);
                if (Directory.Exists(folder))
                    foreach (string leftover in Directory.GetFiles(folder, Path.GetFileName(this.file) + ".*.tmp"))
                        File.Delete(leftover);
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
            Load();
        }

        private static string StableHash(string text)
        {
            using (var sha = SHA256.Create())
                return BitConverter.ToString(sha.ComputeHash(Encoding.UTF8.GetBytes(text.ToUpperInvariant())), 0, 12).Replace("-", "");
        }

        public static string DefaultFolder()
        {
            return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Wangzai", "Office", "Memory");
        }

        public bool Load()
        {
            lock (gate)
            {
                Unreadable = false;
                data = new MemoryData();
                if (!File.Exists(file)) return true;
                try
                {
                    MemoryData parsed;
                    if (!TryParse(File.ReadAllBytes(file), out parsed)) throw new InvalidDataException();
                    data = parsed;
                    return true;
                }
                catch (Exception) { Unreadable = true; return false; }
            }
        }

        private bool TryParse(byte[] raw, out MemoryData parsed)
        {
            parsed = null;
            try
            {
                var candidate = JsonConvert.DeserializeObject<MemoryData>(Encoding.UTF8.GetString(unprotect(raw)), Json.Settings);
                if (candidate == null || candidate.SchemaVersion != 1 || candidate.Items == null || candidate.Revision < 0) return false;
                foreach (MemoryItem item in candidate.Items) MemoryRules.CheckStored(item);
                parsed = candidate;
                return true;
            }
            catch (Exception) { return false; }
        }

        // An explicit reset is the only path that discards an unreadable file.
        public void Reset()
        {
            lock (gate)
            {
                if (File.Exists(file)) File.Delete(file);
                data = new MemoryData();
                Unreadable = false;
            }
        }

        public T Read<T>(Func<MemoryData, T> read)
        {
            lock (gate)
            {
                if (Unreadable) throw new MemoryException("unavailable", "本机记忆暂时无法读取，请重试或在设置中确认后重置。");
                return read(data);
            }
        }

        // Re-open the atomically replaced file at authorization boundaries. A cached
        // snapshot may predate a deletion, reset or revocation in another instance.
        public T ReadFresh<T>(Func<MemoryData, T> read)
        {
            lock (gate)
            {
                if (!Load()) throw new MemoryException("unavailable", "无法核实本机记忆，请重试。");
                return read(data);
            }
        }

        // Mutations work on a private copy and are published only after the disk write succeeds.
        public T Transact<T>(Func<MemoryData, T> change)
        {
            lock (gate)
            {
                if (Unreadable) throw new MemoryException("unavailable", "本机记忆暂时无法读取，请重试或在设置中确认后重置。");
                var work = Json.Clone(data);
                work.Revision++;
                T result = change(work);
                if (work.Items.Count > MemoryRules.MaxItems) throw new MemoryException("quota", "记忆数量已达上限，请先整理或删除部分记忆。");
                foreach (MemoryItem item in work.Items) MemoryRules.CheckStored(item);
                byte[] json = Encoding.UTF8.GetBytes(JsonConvert.SerializeObject(work, Json.Settings));
                if (json.Length > MemoryRules.MaxBytes) throw new MemoryException("quota", "记忆空间已满，请先整理或删除部分记忆。");
                Persist(json);
                data = work;
                return result;
            }
        }

        private void Persist(byte[] json)
        {
            bool held = false;
            using (var cross = new Mutex(false, mutex))
            {
                try
                {
                    try { held = cross.WaitOne(TimeSpan.FromSeconds(5)); }
                    catch (AbandonedMutexException) { held = true; }
                    if (!held) throw new MemoryException("unavailable", "本机记忆正被其他窗口使用，请稍后重试。");
                    long known = data.Revision;
                    MemoryData onDisk;
                    if (File.Exists(file))
                    {
                        if (!TryParse(File.ReadAllBytes(file), out onDisk))
                            throw new MemoryException("unavailable", "本机记忆暂时无法读取，请重试或在设置中确认后重置。");
                        if (onDisk.Revision != known || onDisk.StoreId != data.StoreId)
                        {
                            data = onDisk;
                            throw new MemoryException("conflict", "记忆已在其他窗口更新，请重新打开后再试。");
                        }
                    }
                    else if (known != 0)
                    {
                        data = new MemoryData();
                        throw new MemoryException("conflict", "记忆库已重置，请重新打开。");
                    }
                    string temp = file + "." + Guid.NewGuid().ToString("N") + ".tmp";
                    try
                    {
                        Directory.CreateDirectory(Path.GetDirectoryName(file));
                        File.WriteAllBytes(temp, protect(json));
                        if (File.Exists(file)) File.Replace(temp, file, null);
                        else File.Move(temp, file);
                    }
                    catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
                    {
                        throw new MemoryException("unavailable", "本机记忆未能写入，请检查磁盘空间或目录权限后重试。");
                    }
                    finally { if (File.Exists(temp)) File.Delete(temp); }
                }
                finally { if (held) cross.ReleaseMutex(); }
            }
        }
    }
}
